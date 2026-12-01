#include "IO/AtomicFileWriter.h"
#include "Cryptography/Sha256.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <winternl.h>
#undef GetObject
#endif

namespace Ant::IO
{
    namespace
    {
        [[nodiscard]] constexpr bool IsValidAtomicFileOperation(
            AtomicFileOperation value) noexcept
        {
            return static_cast<std::uint8_t>(value) <=
                static_cast<std::uint8_t>(AtomicFileOperation::InstallIfAbsent);
        }

        [[nodiscard]] constexpr bool IsValidAtomicPathRole(AtomicPathRole value) noexcept
        {
            return static_cast<std::uint8_t>(value) <=
                static_cast<std::uint8_t>(AtomicPathRole::Backup);
        }

        [[nodiscard]] constexpr bool IsValidAtomicPathExpectedState(
            AtomicPathExpectedState value) noexcept
        {
            return static_cast<std::uint8_t>(value) <=
                static_cast<std::uint8_t>(AtomicPathExpectedState::AbsentLeaf);
        }

        [[nodiscard]] constexpr bool IsValidAtomicPathPurpose(
            AtomicPathPurpose value) noexcept
        {
            return static_cast<std::uint8_t>(value) <=
                static_cast<std::uint8_t>(AtomicPathPurpose::ExactObjectRemoval);
        }

        [[nodiscard]] bool HasNonZeroByte(const auto& bytes) noexcept
        {
            return std::ranges::any_of(bytes, [](std::uint8_t value) { return value != 0; });
        }

        [[nodiscard]] std::string BytesToHex(const auto& bytes)
        {
            constexpr std::array<char, 16> Digits = {
                '0', '1', '2', '3', '4', '5', '6', '7',
                '8', '9', 'a', 'b', 'c', 'd', 'e', 'f',
            };
            std::string output;
            output.resize(bytes.size() * 2);
            for (std::size_t index = 0; index < bytes.size(); ++index)
            {
                output[index * 2] = Digits[bytes[index] >> 4u];
                output[index * 2 + 1] = Digits[bytes[index] & 0x0fu];
            }
            return output;
        }

        struct NativeFailure final
        {
            std::uint32_t m_Code = 0;
            std::string m_Reason;
        };

        [[nodiscard]] NativeFailure MakeNativeFailure(
            std::string_view prefix,
            std::uint32_t code)
        {
            std::error_code error(static_cast<int>(code), std::system_category());
            return NativeFailure{
                .m_Code = code,
                .m_Reason = std::string(prefix) + ": " + error.message(),
            };
        }

        [[nodiscard]] AtomicFileResult MakeResult(
            AtomicFileOutcome outcome,
            AtomicFileError error,
            AtomicFilePhase phase,
            std::string reason,
            const AtomicFileEvidence& evidence,
            std::uint32_t nativeError = 0)
        {
            return AtomicFileResult{
                .m_Outcome = outcome,
                .m_Error = error,
                .m_Phase = phase,
                .m_NativeError = nativeError,
                .m_Reason = std::move(reason),
                .m_Evidence = evidence,
            };
        }

        void AppendUint32(std::string& output, std::uint32_t value)
        {
            for (std::size_t byte = 0; byte < 4; ++byte)
            {
                output.push_back(static_cast<char>((value >> (byte * 8u)) & 0xffu));
            }
        }

        void AppendUint64(std::string& output, std::uint64_t value)
        {
            for (std::size_t byte = 0; byte < 8; ++byte)
            {
                output.push_back(static_cast<char>((value >> (byte * 8u)) & 0xffu));
            }
        }

        void AppendBytes(std::string& output, const auto& bytes)
        {
            output.append(
                reinterpret_cast<const char*>(bytes.data()),
                bytes.size());
        }

#if defined(_WIN32)
        class NativeFileHandle final
        {
        public:
            NativeFileHandle() noexcept = default;

            explicit NativeFileHandle(HANDLE handle) noexcept
                : m_Handle(handle)
            {
            }

            NativeFileHandle(const NativeFileHandle&) = delete;
            NativeFileHandle& operator=(const NativeFileHandle&) = delete;

            NativeFileHandle(NativeFileHandle&& other) noexcept
                : m_Handle(std::exchange(other.m_Handle, INVALID_HANDLE_VALUE))
            {
            }

            NativeFileHandle& operator=(NativeFileHandle&& other) noexcept
            {
                if (this != &other)
                {
                    CloseNoThrow();
                    m_Handle = std::exchange(other.m_Handle, INVALID_HANDLE_VALUE);
                }
                return *this;
            }

            ~NativeFileHandle()
            {
                CloseNoThrow();
            }

            [[nodiscard]] bool IsValid() const noexcept
            {
                return m_Handle != INVALID_HANDLE_VALUE;
            }

            [[nodiscard]] HANDLE Get() const noexcept { return m_Handle; }

            [[nodiscard]] NativeFailure Close()
            {
                const std::uint32_t closeError = CloseWithoutAllocation();
                if (closeError != ERROR_SUCCESS)
                {
                    return MakeNativeFailure("could not close file", closeError);
                }
                return {};
            }

            [[nodiscard]] std::uint32_t CloseWithoutAllocation() noexcept
            {
                if (!IsValid())
                {
                    return ERROR_SUCCESS;
                }
                const HANDLE handle = std::exchange(m_Handle, INVALID_HANDLE_VALUE);
                if (::CloseHandle(handle) == 0)
                {
                    return ::GetLastError();
                }
                return ERROR_SUCCESS;
            }

        private:
            void CloseNoThrow() noexcept
            {
                (void)CloseWithoutAllocation();
            }

            HANDLE m_Handle = INVALID_HANDLE_VALUE;
        };

        [[nodiscard]] VolumeIdentity MakeVolumeIdentity(std::uint64_t serial) noexcept
        {
            VolumeIdentity identity;
            for (std::size_t byte = 0; byte < 8; ++byte)
            {
                identity.m_Value[byte] =
                    static_cast<std::uint8_t>(serial >> (byte * 8u));
            }
            return identity;
        }

        [[nodiscard]] std::optional<FileIdentity> QueryFileIdentity(HANDLE handle) noexcept
        {
            FILE_ID_INFO nativeIdentity{};
            if (::GetFileInformationByHandleEx(
                    handle,
                    FileIdInfo,
                    &nativeIdentity,
                    sizeof(nativeIdentity)) == 0)
            {
                return std::nullopt;
            }

            FileIdentity identity;
            identity.m_Volume = MakeVolumeIdentity(nativeIdentity.VolumeSerialNumber);
            static_assert(sizeof(nativeIdentity.FileId.Identifier) == identity.m_Value.size());
            std::memcpy(
                identity.m_Value.data(),
                nativeIdentity.FileId.Identifier,
                identity.m_Value.size());
            return identity;
        }

        [[nodiscard]] std::optional<std::filesystem::path> QueryCanonicalPath(HANDLE handle)
        {
            const DWORD required = ::GetFinalPathNameByHandleW(
                handle,
                nullptr,
                0,
                FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            if (required == 0)
            {
                return std::nullopt;
            }

            std::wstring path(required, L'\0');
            const DWORD written = ::GetFinalPathNameByHandleW(
                handle,
                path.data(),
                required,
                FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            if (written == 0 || written >= required)
            {
                return std::nullopt;
            }
            path.resize(written);
            constexpr std::wstring_view ExtendedPrefix = L"\\\\?\\";
            if (path.starts_with(ExtendedPrefix))
            {
                path.erase(0, ExtendedPrefix.size());
            }
            return std::filesystem::path(std::move(path)).lexically_normal();
        }

        struct HandleFacts final
        {
            bool m_bSuccess = false;
            bool m_bRegularFile = false;
            bool m_bReparsePoint = false;
            DWORD m_Attributes = 0;
            std::uint32_t m_NativeError = ERROR_SUCCESS;
            std::string_view m_FailureReason;
        };

        [[nodiscard]] HandleFacts QueryHandleFacts(HANDLE handle) noexcept
        {
            FILE_ATTRIBUTE_TAG_INFO tag{};
            if (::GetFileInformationByHandleEx(
                    handle,
                    FileAttributeTagInfo,
                    &tag,
                    sizeof(tag)) == 0)
            {
                return HandleFacts{
                    .m_NativeError = ::GetLastError(),
                    .m_FailureReason =
                        "could not inspect authorized path attributes",
                };
            }
            constexpr DWORD UnsupportedAttributes =
                FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS |
                FILE_ATTRIBUTE_RECALL_ON_OPEN;
            if ((tag.FileAttributes & UnsupportedAttributes) != 0)
            {
                return HandleFacts{
                    .m_FailureReason =
                        "authorized path is offline, recalled, or provider-backed",
                };
            }
            const bool bDirectory = (tag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool bReparse = (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            return HandleFacts{
                .m_bSuccess = true,
                .m_bRegularFile = !bDirectory && !bReparse,
                .m_bReparsePoint = bReparse,
                .m_Attributes = tag.FileAttributes,
            };
        }

        [[nodiscard]] NativeFileHandle OpenDirectory(const std::filesystem::path& path) noexcept
        {
            return NativeFileHandle(::CreateFileW(
                path.c_str(),
                FILE_READ_ATTRIBUTES | FILE_TRAVERSE,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                nullptr));
        }

        struct BackendProbe final
        {
            bool m_bSupported = false;
            std::filesystem::path m_CanonicalDirectory;
            VolumeIdentity m_Volume;
            NativeFailure m_Failure;
        };

        [[nodiscard]] BackendProbe ProbeDirectory(const std::filesystem::path& directory)
        {
            NativeFileHandle handle = OpenDirectory(directory);
            if (!handle.IsValid())
            {
                return BackendProbe{
                    .m_Failure = MakeNativeFailure(
                        "could not open atomic-file directory",
                        ::GetLastError()),
                };
            }

            const std::optional<std::filesystem::path> canonical =
                QueryCanonicalPath(handle.Get());
            const std::optional<FileIdentity> identity = QueryFileIdentity(handle.Get());
            if (!canonical.has_value() || !identity.has_value())
            {
                return BackendProbe{
                    .m_Failure = NativeFailure{
                        .m_Reason = "could not prove canonical directory identity",
                    },
                };
            }

            FILE_ATTRIBUTE_TAG_INFO tagInfo{};
            if (::GetFileInformationByHandleEx(
                    handle.Get(),
                    FileAttributeTagInfo,
                    &tagInfo,
                    sizeof(tagInfo)) == 0)
            {
                return BackendProbe{
                    .m_Failure = MakeNativeFailure(
                        "could not inspect atomic-file directory attributes",
                        ::GetLastError()),
                };
            }

            constexpr DWORD UnsupportedAttributes =
                FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE |
                FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN;
            if ((tagInfo.FileAttributes & UnsupportedAttributes) != 0)
            {
                return BackendProbe{
                    .m_Failure = NativeFailure{
                        .m_Reason = "atomic replacement rejects reparse, offline, or recalled storage",
                    },
                };
            }

            std::array<wchar_t, MAX_PATH + 1> volumeRoot{};
            if (::GetVolumePathNameW(
                    canonical->c_str(),
                    volumeRoot.data(),
                    static_cast<DWORD>(volumeRoot.size())) == 0)
            {
                return BackendProbe{
                    .m_Failure = MakeNativeFailure(
                        "could not resolve atomic-file volume",
                        ::GetLastError()),
                };
            }
            if (::GetDriveTypeW(volumeRoot.data()) != DRIVE_FIXED)
            {
                return BackendProbe{
                    .m_Failure = NativeFailure{
                        .m_Reason = "atomic replacement requires a local fixed volume",
                    },
                };
            }

            std::array<wchar_t, 32> fileSystemName{};
            if (::GetVolumeInformationW(
                    volumeRoot.data(),
                    nullptr,
                    0,
                    nullptr,
                    nullptr,
                    nullptr,
                    fileSystemName.data(),
                    static_cast<DWORD>(fileSystemName.size())) == 0)
            {
                return BackendProbe{
                    .m_Failure = MakeNativeFailure(
                        "could not inspect atomic-file filesystem",
                        ::GetLastError()),
                };
            }
            if (_wcsicmp(fileSystemName.data(), L"NTFS") != 0)
            {
                return BackendProbe{
                    .m_Failure = NativeFailure{
                        .m_Reason = "atomic replacement requires NTFS",
                    },
                };
            }

            return BackendProbe{
                .m_bSupported = true,
                .m_CanonicalDirectory = *canonical,
                .m_Volume = identity->m_Volume,
            };
        }

        struct SnapshotResult final
        {
            bool m_bSuccess = false;
            FileSnapshotEvidence m_Evidence;
            std::string m_Content;
            NativeFileHandle m_Handle;
            NativeFailure m_Failure;
        };

        [[nodiscard]] SnapshotResult CaptureSnapshot(
            const std::filesystem::path& path,
            bool bRetainHandle,
            bool bDeleteAccess = false)
        {
            const DWORD desiredAccess = GENERIC_READ | (bDeleteAccess ? DELETE : 0u);
            const DWORD shareMode = FILE_SHARE_READ | FILE_SHARE_DELETE;
            NativeFileHandle handle(::CreateFileW(
                path.c_str(),
                desiredAccess,
                shareMode,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT |
                    FILE_FLAG_SEQUENTIAL_SCAN,
                nullptr));
            if (!handle.IsValid())
            {
                return SnapshotResult{
                    .m_Failure = MakeNativeFailure("could not open file snapshot", ::GetLastError()),
                };
            }

            const HandleFacts facts = QueryHandleFacts(handle.Get());
            if (!facts.m_bSuccess || !facts.m_bRegularFile || facts.m_bReparsePoint)
            {
                const std::string_view failureReason =
                    facts.m_FailureReason.empty()
                    ? std::string_view(
                          "file snapshot requires a regular non-reparse file")
                    : facts.m_FailureReason;
                return SnapshotResult{
                    .m_Failure = facts.m_NativeError != ERROR_SUCCESS
                        ? MakeNativeFailure(failureReason, facts.m_NativeError)
                        : NativeFailure{.m_Reason = std::string(failureReason)},
                };
            }
            const std::optional<FileIdentity> initialIdentity = QueryFileIdentity(handle.Get());
            const std::optional<std::filesystem::path> canonical = QueryCanonicalPath(handle.Get());
            LARGE_INTEGER nativeSize{};
            if (!initialIdentity.has_value() || !canonical.has_value() ||
                ::GetFileSizeEx(handle.Get(), &nativeSize) == 0 || nativeSize.QuadPart < 0 ||
                static_cast<std::uint64_t>(nativeSize.QuadPart) >
                    std::numeric_limits<std::size_t>::max())
            {
                return SnapshotResult{
                    .m_Failure = MakeNativeFailure(
                        "could not inspect file snapshot",
                        ::GetLastError()),
                };
            }

            std::string bytes;
            bytes.resize(static_cast<std::size_t>(nativeSize.QuadPart));
            std::size_t offset = 0;
            while (offset < bytes.size())
            {
                const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
                    bytes.size() - offset,
                    std::numeric_limits<DWORD>::max()));
                DWORD read = 0;
                if (::ReadFile(handle.Get(), bytes.data() + offset, requested, &read, nullptr) == 0)
                {
                    return SnapshotResult{
                        .m_Failure = MakeNativeFailure(
                            "could not read file snapshot",
                            ::GetLastError()),
                    };
                }
                if (read == 0)
                {
                    return SnapshotResult{
                        .m_Failure = NativeFailure{
                            .m_Reason = "file snapshot ended before its captured byte count",
                        },
                    };
                }
                offset += static_cast<std::size_t>(read);
            }

            char extraByte = 0;
            DWORD extraRead = 0;
            if (::ReadFile(handle.Get(), &extraByte, 1, &extraRead, nullptr) == 0)
            {
                return SnapshotResult{
                    .m_Failure = MakeNativeFailure(
                        "could not finish file snapshot",
                        ::GetLastError()),
                };
            }
            const std::optional<FileIdentity> finalIdentity = QueryFileIdentity(handle.Get());
            LARGE_INTEGER finalSize{};
            if (extraRead != 0 || !finalIdentity.has_value() ||
                ::GetFileSizeEx(handle.Get(), &finalSize) == 0 ||
                finalSize.QuadPart != nativeSize.QuadPart ||
                *finalIdentity != *initialIdentity)
            {
                return SnapshotResult{
                    .m_Failure = NativeFailure{
                        .m_Reason = "file changed while its snapshot was captured",
                    },
                };
            }

            SnapshotResult result;
            result.m_bSuccess = true;
            result.m_Evidence = FileSnapshotEvidence{
                .m_CanonicalPath = *canonical,
                .m_Volume = initialIdentity->m_Volume,
                .m_File = *initialIdentity,
                .m_Content = AtomicFileWriter::ComputeFingerprint(bytes),
                .m_bPresent = true,
            };
            result.m_Content = std::move(bytes);
            if (bRetainHandle)
            {
                result.m_Handle = std::move(handle);
            }
            return result;
        }

        [[nodiscard]] SnapshotResult CaptureSnapshotFromHandle(
            HANDLE handle,
            std::size_t maximumBytes = std::numeric_limits<std::size_t>::max())
        {
            if (handle == nullptr || handle == INVALID_HANDLE_VALUE)
            {
                return SnapshotResult{
                    .m_Failure = NativeFailure{.m_Reason = "authorized file handle is invalid"},
                };
            }
            LARGE_INTEGER zero{};
            if (::SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN) == 0)
            {
                return SnapshotResult{
                    .m_Failure = MakeNativeFailure(
                        "could not seek authorized file",
                        ::GetLastError()),
                };
            }
            const std::optional<FileIdentity> initialIdentity = QueryFileIdentity(handle);
            const std::optional<std::filesystem::path> canonical = QueryCanonicalPath(handle);
            LARGE_INTEGER nativeSize{};
            if (!initialIdentity.has_value() || !canonical.has_value() ||
                ::GetFileSizeEx(handle, &nativeSize) == 0 || nativeSize.QuadPart < 0 ||
                static_cast<std::uint64_t>(nativeSize.QuadPart) >
                    std::numeric_limits<std::size_t>::max())
            {
                return SnapshotResult{
                    .m_Failure = MakeNativeFailure(
                        "could not inspect authorized file",
                        ::GetLastError()),
                };
            }
            const std::size_t byteCount = static_cast<std::size_t>(nativeSize.QuadPart);
            if (byteCount > maximumBytes)
            {
                return SnapshotResult{
                    .m_Failure = NativeFailure{
                        .m_Code = ERROR_FILE_TOO_LARGE,
                        .m_Reason = "authorized file exceeds its fixed read limit",
                    },
                };
            }

            std::string bytes(byteCount, '\0');
            std::size_t offset = 0;
            while (offset < bytes.size())
            {
                const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
                    bytes.size() - offset,
                    std::numeric_limits<DWORD>::max()));
                DWORD read = 0;
                if (::ReadFile(handle, bytes.data() + offset, requested, &read, nullptr) == 0)
                {
                    return SnapshotResult{
                        .m_Failure = MakeNativeFailure(
                            "could not read authorized file",
                            ::GetLastError()),
                    };
                }
                if (read == 0)
                {
                    return SnapshotResult{
                        .m_Failure = NativeFailure{
                            .m_Reason = "authorized file ended before its captured byte count",
                        },
                    };
                }
                offset += read;
            }
            char extraByte = 0;
            DWORD extraRead = 0;
            if (::ReadFile(handle, &extraByte, 1, &extraRead, nullptr) == 0)
            {
                return SnapshotResult{
                    .m_Failure = MakeNativeFailure(
                        "could not finish authorized file read",
                        ::GetLastError()),
                };
            }
            const std::optional<FileIdentity> finalIdentity = QueryFileIdentity(handle);
            LARGE_INTEGER finalSize{};
            if (extraRead != 0 || !finalIdentity.has_value() ||
                ::GetFileSizeEx(handle, &finalSize) == 0 ||
                finalSize.QuadPart != nativeSize.QuadPart ||
                *finalIdentity != *initialIdentity)
            {
                return SnapshotResult{
                    .m_Failure = NativeFailure{
                        .m_Reason = "authorized file changed while it was read",
                    },
                };
            }
            (void)::SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN);
            return SnapshotResult{
                .m_bSuccess = true,
                .m_Evidence = FileSnapshotEvidence{
                    .m_CanonicalPath = *canonical,
                    .m_Volume = initialIdentity->m_Volume,
                    .m_File = *initialIdentity,
                    .m_Content = AtomicFileWriter::ComputeFingerprint(bytes),
                    .m_bPresent = true,
                },
                .m_Content = std::move(bytes),
            };
        }

        inline constexpr std::size_t CanonicalPathBufferSlack = 5u;

        [[nodiscard]] bool VerifyExactOpenHandleWithoutAllocation(
            HANDLE handle,
            const FileIdentity& expectedIdentity,
            const ContentFingerprint& expectedContent,
            const std::filesystem::path& expectedPath,
            std::span<char> readBuffer,
            std::span<wchar_t> finalPathBuffer) noexcept
        {
            if (handle == nullptr || handle == INVALID_HANDLE_VALUE ||
                !expectedIdentity.IsValid() || !expectedContent.IsValid() ||
                expectedPath.empty() ||
                expectedContent.m_ByteCount != readBuffer.size() ||
                finalPathBuffer.empty() ||
                finalPathBuffer.size() > std::numeric_limits<DWORD>::max())
            {
                return false;
            }

            FILE_ATTRIBUTE_TAG_INFO tag{};
            constexpr DWORD UnsupportedAttributes =
                FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS |
                FILE_ATTRIBUTE_RECALL_ON_OPEN;
            if (::GetFileInformationByHandleEx(
                    handle,
                    FileAttributeTagInfo,
                    &tag,
                    sizeof(tag)) == 0 ||
                (tag.FileAttributes &
                 (UnsupportedAttributes | FILE_ATTRIBUTE_DIRECTORY |
                  FILE_ATTRIBUTE_REPARSE_POINT)) != 0)
            {
                return false;
            }

            const DWORD pathLength = ::GetFinalPathNameByHandleW(
                handle,
                finalPathBuffer.data(),
                static_cast<DWORD>(finalPathBuffer.size()),
                FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            if (pathLength == 0 || pathLength >= finalPathBuffer.size())
            {
                return false;
            }
            std::wstring_view resolved(finalPathBuffer.data(), pathLength);
            constexpr std::wstring_view ExtendedPrefix = L"\\\\?\\";
            if (resolved.starts_with(ExtendedPrefix))
            {
                resolved.remove_prefix(ExtendedPrefix.size());
            }
            if (resolved != expectedPath.native())
            {
                return false;
            }

            const std::optional<FileIdentity> initialIdentity = QueryFileIdentity(handle);
            LARGE_INTEGER initialSize{};
            LARGE_INTEGER zero{};
            if (!initialIdentity.has_value() || *initialIdentity != expectedIdentity ||
                ::GetFileSizeEx(handle, &initialSize) == 0 || initialSize.QuadPart < 0 ||
                static_cast<std::uint64_t>(initialSize.QuadPart) !=
                    expectedContent.m_ByteCount ||
                ::SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN) == 0)
            {
                return false;
            }

            std::size_t offset = 0;
            while (offset < readBuffer.size())
            {
                const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
                    readBuffer.size() - offset,
                    std::numeric_limits<DWORD>::max()));
                DWORD read = 0;
                if (::ReadFile(
                        handle,
                        readBuffer.data() + offset,
                        requested,
                        &read,
                        nullptr) == 0 ||
                    read == 0)
                {
                    return false;
                }
                offset += read;
            }
            char extra = 0;
            DWORD extraRead = 0;
            if (::ReadFile(handle, &extra, 1, &extraRead, nullptr) == 0 || extraRead != 0)
            {
                return false;
            }

            const std::optional<FileIdentity> finalIdentity = QueryFileIdentity(handle);
            LARGE_INTEGER finalSize{};
            (void)::SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN);
            if (!finalIdentity.has_value() || *finalIdentity != expectedIdentity ||
                ::GetFileSizeEx(handle, &finalSize) == 0 ||
                finalSize.QuadPart != initialSize.QuadPart)
            {
                return false;
            }
            std::string_view bytes;
            if (!readBuffer.empty())
            {
                bytes = std::string_view(readBuffer.data(), readBuffer.size());
            }
            return AtomicFileWriter::ComputeFingerprint(bytes) == expectedContent;
        }

        [[nodiscard]] bool IsSingleNormalizedLeaf(const std::filesystem::path& leaf) noexcept
        {
            using PathChar = std::filesystem::path::value_type;
            const std::basic_string_view<PathChar> native(leaf.native());
            constexpr PathChar Dot = static_cast<PathChar>('.');
            if (native.empty() ||
                (native.size() == 1 && native[0] == Dot) ||
                (native.size() == 2 && native[0] == Dot && native[1] == Dot))
            {
                return false;
            }
            return native.find(static_cast<PathChar>('/')) ==
                    std::basic_string_view<PathChar>::npos &&
                native.find(static_cast<PathChar>('\\')) ==
                    std::basic_string_view<PathChar>::npos &&
                native.find(static_cast<PathChar>(':')) ==
                    std::basic_string_view<PathChar>::npos;
        }

        struct RelativeOpenResult final
        {
            NativeFileHandle m_Handle;
            std::uint32_t m_NativeError = ERROR_SUCCESS;
            bool m_bAbsent = false;
        };

        [[nodiscard]] RelativeOpenResult OpenRelativeExisting(
            HANDLE parent,
            std::wstring_view leaf,
            ACCESS_MASK desiredAccess,
            ULONG shareAccess) noexcept
        {
            using NtCreateFileFunction = NTSTATUS(NTAPI*)(
                PHANDLE,
                ACCESS_MASK,
                POBJECT_ATTRIBUTES,
                PIO_STATUS_BLOCK,
                PLARGE_INTEGER,
                ULONG,
                ULONG,
                ULONG,
                ULONG,
                PVOID,
                ULONG);
            using RtlNtStatusToDosErrorFunction = ULONG(WINAPI*)(NTSTATUS);
            const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
            const auto ntCreateFile = reinterpret_cast<NtCreateFileFunction>(
                ::GetProcAddress(ntdll, "NtCreateFile"));
            const auto statusToDosError = reinterpret_cast<RtlNtStatusToDosErrorFunction>(
                ::GetProcAddress(ntdll, "RtlNtStatusToDosError"));
            if (ntCreateFile == nullptr || statusToDosError == nullptr ||
                leaf.size() > std::numeric_limits<USHORT>::max() / sizeof(wchar_t))
            {
                return RelativeOpenResult{.m_NativeError = ERROR_NOT_SUPPORTED};
            }

            UNICODE_STRING name{};
            name.Buffer = const_cast<PWSTR>(leaf.data());
            name.Length = static_cast<USHORT>(leaf.size() * sizeof(wchar_t));
            name.MaximumLength = name.Length;
            OBJECT_ATTRIBUTES attributes{};
            attributes.Length = sizeof(attributes);
            attributes.RootDirectory = parent;
            attributes.ObjectName = &name;
            attributes.Attributes = OBJ_CASE_INSENSITIVE;
            IO_STATUS_BLOCK statusBlock{};
            HANDLE opened = INVALID_HANDLE_VALUE;
            constexpr ULONG FileOpen = 1;
            constexpr ULONG OpenOptions =
                0x00000020u | 0x00000040u | 0x00200000u;
            const NTSTATUS status = ntCreateFile(
                &opened,
                desiredAccess | SYNCHRONIZE,
                &attributes,
                &statusBlock,
                nullptr,
                FILE_ATTRIBUTE_NORMAL,
                shareAccess,
                FileOpen,
                OpenOptions,
                nullptr,
                0);
            if (status >= 0)
            {
                return RelativeOpenResult{.m_Handle = NativeFileHandle(opened)};
            }
            const ULONG nativeError = statusToDosError(status);
            return RelativeOpenResult{
                .m_NativeError = nativeError,
                .m_bAbsent = nativeError == ERROR_FILE_NOT_FOUND ||
                    nativeError == ERROR_PATH_NOT_FOUND,
            };
        }

        struct NativeFileRenameInformation final
        {
            BOOLEAN m_ReplaceIfExists = FALSE;
            HANDLE m_RootDirectory = nullptr;
            ULONG m_FileNameLength = 0;
            WCHAR m_FileName[1]{};
        };

        [[nodiscard]] bool RenameOpenHandleNoReplace(
            HANDLE handle,
            HANDLE destinationParent,
            std::wstring_view destinationLeaf,
            std::vector<std::byte>& storage,
            std::uint32_t& nativeError) noexcept
        {
            using NtSetInformationFileFunction = NTSTATUS(NTAPI*)(
                HANDLE,
                PIO_STATUS_BLOCK,
                PVOID,
                ULONG,
                FILE_INFORMATION_CLASS);
            using RtlNtStatusToDosErrorFunction = ULONG(WINAPI*)(NTSTATUS);
            const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
            const auto ntSetInformationFile =
                reinterpret_cast<NtSetInformationFileFunction>(
                    ::GetProcAddress(ntdll, "NtSetInformationFile"));
            const auto statusToDosError =
                reinterpret_cast<RtlNtStatusToDosErrorFunction>(
                    ::GetProcAddress(ntdll, "RtlNtStatusToDosError"));
            const std::size_t nameBytes = destinationLeaf.size() * sizeof(wchar_t);
            const std::size_t required =
                offsetof(NativeFileRenameInformation, m_FileName) + nameBytes;
            if (storage.size() < required || nameBytes > std::numeric_limits<DWORD>::max())
            {
                nativeError = ERROR_INSUFFICIENT_BUFFER;
                return false;
            }
            if (ntSetInformationFile == nullptr || statusToDosError == nullptr ||
                destinationParent == nullptr || destinationParent == INVALID_HANDLE_VALUE)
            {
                nativeError = ERROR_NOT_SUPPORTED;
                return false;
            }
            std::fill(storage.begin(), storage.end(), std::byte{});
            auto* renameInfo =
                reinterpret_cast<NativeFileRenameInformation*>(storage.data());
            renameInfo->m_ReplaceIfExists = FALSE;
            renameInfo->m_RootDirectory = destinationParent;
            renameInfo->m_FileNameLength = static_cast<ULONG>(nameBytes);
            std::memcpy(renameInfo->m_FileName, destinationLeaf.data(), nameBytes);
            IO_STATUS_BLOCK statusBlock{};
            constexpr FILE_INFORMATION_CLASS NativeFileRenameInformationClass =
                static_cast<FILE_INFORMATION_CLASS>(10);
            const NTSTATUS status = ntSetInformationFile(
                handle,
                &statusBlock,
                renameInfo,
                static_cast<ULONG>(required),
                NativeFileRenameInformationClass);
            if (status < 0)
            {
                nativeError = statusToDosError(status);
                return false;
            }
            nativeError = ERROR_SUCCESS;
            return true;
        }

        struct NativeFileLinkInformation final
        {
            BOOLEAN m_ReplaceIfExists = FALSE;
            HANDLE m_RootDirectory = nullptr;
            ULONG m_FileNameLength = 0;
            WCHAR m_FileName[1]{};
        };

        [[nodiscard]] bool CreateHardLinkFromOpenHandleNoReplace(
            HANDLE handle,
            HANDLE destinationParent,
            std::wstring_view destinationLeaf,
            std::vector<std::byte>& storage,
            std::uint32_t& nativeError) noexcept
        {
            using NtSetInformationFileFunction = NTSTATUS(NTAPI*)(
                HANDLE,
                PIO_STATUS_BLOCK,
                PVOID,
                ULONG,
                FILE_INFORMATION_CLASS);
            using RtlNtStatusToDosErrorFunction = ULONG(WINAPI*)(NTSTATUS);
            const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
            const auto ntSetInformationFile =
                reinterpret_cast<NtSetInformationFileFunction>(
                    ::GetProcAddress(ntdll, "NtSetInformationFile"));
            const auto statusToDosError =
                reinterpret_cast<RtlNtStatusToDosErrorFunction>(
                    ::GetProcAddress(ntdll, "RtlNtStatusToDosError"));
            const std::size_t nameBytes = destinationLeaf.size() * sizeof(wchar_t);
            const std::size_t required =
                offsetof(NativeFileLinkInformation, m_FileName) + nameBytes;
            if (storage.size() < required || nameBytes > std::numeric_limits<ULONG>::max())
            {
                nativeError = ERROR_INSUFFICIENT_BUFFER;
                return false;
            }
            if (ntSetInformationFile == nullptr || statusToDosError == nullptr ||
                handle == nullptr || handle == INVALID_HANDLE_VALUE ||
                destinationParent == nullptr ||
                destinationParent == INVALID_HANDLE_VALUE)
            {
                nativeError = ERROR_NOT_SUPPORTED;
                return false;
            }
            std::fill(storage.begin(), storage.end(), std::byte{});
            auto* linkInfo =
                reinterpret_cast<NativeFileLinkInformation*>(storage.data());
            linkInfo->m_ReplaceIfExists = FALSE;
            linkInfo->m_RootDirectory = destinationParent;
            linkInfo->m_FileNameLength = static_cast<ULONG>(nameBytes);
            std::memcpy(linkInfo->m_FileName, destinationLeaf.data(), nameBytes);
            IO_STATUS_BLOCK statusBlock{};
            constexpr FILE_INFORMATION_CLASS NativeFileLinkInformationClass =
                static_cast<FILE_INFORMATION_CLASS>(11);
            const NTSTATUS status = ntSetInformationFile(
                handle,
                &statusBlock,
                linkInfo,
                static_cast<ULONG>(required),
                NativeFileLinkInformationClass);
            if (status < 0)
            {
                nativeError = statusToDosError(status);
                return false;
            }
            nativeError = ERROR_SUCCESS;
            return true;
        }

        struct ExactDispositionResult final
        {
            bool m_bRemoved = false;
            std::uint32_t m_NativeError = ERROR_SUCCESS;
        };

        [[nodiscard]] ExactDispositionResult DisposeExactOpenHandle(
            NativeFileHandle& handle,
            const std::filesystem::path& expectedPath,
            const FileIdentity& expectedIdentity,
            AtomicFileTestFault fault = AtomicFileTestFault::None) noexcept
        {
            if (!handle.IsValid() || expectedPath.empty() ||
                !expectedIdentity.IsValid())
            {
                return ExactDispositionResult{.m_NativeError = ERROR_INVALID_HANDLE};
            }
            if (fault == AtomicFileTestFault::ExactRemovalDispositionFailure)
            {
                const std::uint32_t closeError =
                    handle.CloseWithoutAllocation();
                return ExactDispositionResult{
                    .m_NativeError = closeError != ERROR_SUCCESS
                        ? closeError
                        : ERROR_ACCESS_DENIED,
                };
            }
            if (fault == AtomicFileTestFault::ExactRemovalCloseFailure)
            {
                // The deterministic seam exercises fail-closed result mapping
                // without marking the file delete-pending. A real CloseHandle
                // error after disposition is likewise never reported as
                // success.
                (void)handle.CloseWithoutAllocation();
                return ExactDispositionResult{.m_NativeError = ERROR_INVALID_HANDLE};
            }

            FILE_DISPOSITION_INFO_EX disposition{
                .Flags = FILE_DISPOSITION_FLAG_DELETE |
                    FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
                    FILE_DISPOSITION_FLAG_FORCE_IMAGE_SECTION_CHECK,
            };
            if (::SetFileInformationByHandle(
                    handle.Get(),
                    FileDispositionInfoEx,
                    &disposition,
                    sizeof(disposition)) == 0)
            {
                const std::uint32_t dispositionError = ::GetLastError();
                const std::uint32_t closeError =
                    handle.CloseWithoutAllocation();
                return ExactDispositionResult{
                    .m_NativeError = dispositionError != ERROR_SUCCESS
                        ? dispositionError
                        : closeError,
                };
            }
            const std::uint32_t closeError = handle.CloseWithoutAllocation();
            if (closeError != ERROR_SUCCESS)
            {
                return ExactDispositionResult{.m_NativeError = closeError};
            }

            NativeFileHandle current(::CreateFileW(
                expectedPath.c_str(),
                FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
                nullptr));
            if (!current.IsValid())
            {
                const std::uint32_t openError = ::GetLastError();
                if (openError == ERROR_FILE_NOT_FOUND ||
                    openError == ERROR_PATH_NOT_FOUND)
                {
                    return ExactDispositionResult{.m_bRemoved = true};
                }
                return ExactDispositionResult{.m_NativeError = openError};
            }
            const std::optional<FileIdentity> currentIdentity =
                QueryFileIdentity(current.Get());
            if (currentIdentity.has_value() && *currentIdentity != expectedIdentity)
            {
                return ExactDispositionResult{.m_bRemoved = true};
            }
            std::uint32_t identityError = currentIdentity.has_value()
                ? ERROR_DELETE_PENDING
                : ::GetLastError();
            if (identityError == ERROR_SUCCESS)
            {
                identityError = ERROR_GEN_FAILURE;
            }
            return ExactDispositionResult{
                .m_NativeError = identityError,
            };
        }

        [[nodiscard]] bool DeleteExactFile(
            const std::filesystem::path& path,
            const FileSnapshotEvidence& expected) noexcept
        {
            try
            {
                NativeFileHandle handle(::CreateFileW(
                    path.c_str(),
                    GENERIC_READ | DELETE,
                    FILE_SHARE_READ | FILE_SHARE_DELETE,
                    nullptr,
                    OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT |
                        FILE_FLAG_SEQUENTIAL_SCAN,
                    nullptr));
                if (!handle.IsValid())
                {
                    return false;
                }
                const HandleFacts facts = QueryHandleFacts(handle.Get());
                if (!facts.m_bSuccess || !facts.m_bRegularFile || facts.m_bReparsePoint)
                {
                    return false;
                }
                SnapshotResult observed = CaptureSnapshotFromHandle(handle.Get());
                if (!observed.m_bSuccess || !expected.m_bPresent ||
                    observed.m_Evidence.m_CanonicalPath != path ||
                    observed.m_Evidence.m_File != expected.m_File ||
                    observed.m_Evidence.m_Content != expected.m_Content)
                {
                    return false;
                }
                return DisposeExactOpenHandle(
                           handle,
                           path,
                           expected.m_File)
                    .m_bRemoved;
            }
            catch (...)
            {
                return false;
            }
        }

        [[nodiscard]] bool DeleteExactOpenHandle(
            NativeFileHandle& handle,
            const FileSnapshotEvidence& expected,
            const std::filesystem::path& expectedPath) noexcept
        {
            try
            {
                SnapshotResult observed = CaptureSnapshotFromHandle(handle.Get());
                if (!observed.m_bSuccess || observed.m_Evidence.m_File != expected.m_File ||
                    observed.m_Evidence.m_Content != expected.m_Content)
                {
                    return false;
                }
                return DisposeExactOpenHandle(
                           handle,
                           expectedPath,
                           expected.m_File)
                    .m_bRemoved;
            }
            catch (...)
            {
                return false;
            }
        }

        [[nodiscard]] std::string PathToUtf8(const std::filesystem::path& path)
        {
            const std::wstring wide = path.native();
            if (wide.empty())
            {
                return {};
            }
            const int required = ::WideCharToMultiByte(
                CP_UTF8,
                WC_ERR_INVALID_CHARS,
                wide.data(),
                static_cast<int>(wide.size()),
                nullptr,
                0,
                nullptr,
                nullptr);
            if (required <= 0)
            {
                return {};
            }
            std::string result(static_cast<std::size_t>(required), '\0');
            if (::WideCharToMultiByte(
                    CP_UTF8,
                    WC_ERR_INVALID_CHARS,
                    wide.data(),
                    static_cast<int>(wide.size()),
                    result.data(),
                    required,
                    nullptr,
                    nullptr) != required)
            {
                return {};
            }
            return result;
        }

#else
        struct NativeFileHandle final
        {
        };

        [[nodiscard]] std::string PathToUtf8(const std::filesystem::path& path)
        {
            return path.generic_string();
        }
#endif

        constexpr std::size_t MaximumRecordBytes = AtomicRecordMaxBytes;
        constexpr std::size_t MaximumRecordFrames = AtomicRecordMaxCompleteFrames;
        constexpr std::size_t MaximumSerializedPathBytes =
            AtomicRecordMaxPathUtf8Bytes;

        static_assert(MaximumRecordBytes == 512u * 1024u);
        static_assert(MaximumRecordFrames == 64u);
        static_assert(MaximumSerializedPathBytes == 64u * 1024u);

        enum class RecordSerializeFailure : std::uint8_t
        {
            None,
            Encoding,
            InvalidEvidence,
            Limits,
        };

        struct SerializedRecordHeader final
        {
            RecordSerializeFailure m_Failure = RecordSerializeFailure::None;
            std::string m_Bytes;
        };

        void AppendString(std::string& output, std::string_view value)
        {
            AppendUint32(output, static_cast<std::uint32_t>(value.size()));
            output.append(value);
        }

        [[nodiscard]] RecordSerializeFailure EncodeRecordPath(
            const std::filesystem::path& path,
            std::string& output)
        {
            output = PathToUtf8(path);
            if (!path.empty() && output.empty())
            {
                return RecordSerializeFailure::Encoding;
            }
            if (output.size() > MaximumSerializedPathBytes)
            {
                return RecordSerializeFailure::Limits;
            }
            return RecordSerializeFailure::None;
        }

        void AppendGuid(std::string& output, const Ant::Guid& guid)
        {
            AppendUint32(output, guid.m_A);
            AppendUint32(output, guid.m_B);
            AppendUint32(output, guid.m_C);
            AppendUint32(output, guid.m_D);
        }

        void AppendSnapshot(
            std::string& output,
            const FileSnapshotEvidence& snapshot,
            std::string_view encodedPath)
        {
            output.push_back(snapshot.m_bPresent ? '\1' : '\0');
            AppendString(output, encodedPath);
            AppendBytes(output, snapshot.m_Volume.m_Value);
            AppendBytes(output, snapshot.m_File.m_Volume.m_Value);
            AppendBytes(output, snapshot.m_File.m_Value);
            AppendUint64(output, snapshot.m_Content.m_ByteCount);
            AppendBytes(output, snapshot.m_Content.m_Sha256);
        }

        [[nodiscard]] bool IsValidRecordHeaderSemantics(
            AtomicFileOperation operation,
            const AtomicFileEvidence& evidence) noexcept
        {
            if (!IsValidAtomicFileOperation(operation) ||
                evidence.m_OperationId.IsZero() || evidence.m_BackendName.empty() ||
                evidence.m_TargetPath.empty() || evidence.m_CandidatePath.empty() ||
                evidence.m_BackupPath.empty() || evidence.m_RecordPath.empty())
            {
                return false;
            }
            const bool bReplaceExisting =
                operation == AtomicFileOperation::ReplaceExisting;
            const bool bBaselineTupleValid = evidence.m_Baseline.m_bPresent
                ? evidence.m_Baseline.m_Volume.IsValid() &&
                    evidence.m_Baseline.m_File.IsValid() &&
                    evidence.m_Baseline.m_Content.IsValid() &&
                    evidence.m_Baseline.m_File.m_Volume ==
                        evidence.m_Baseline.m_Volume
                : evidence.m_Baseline.m_Volume.IsValid() &&
                    evidence.m_Baseline.m_File == FileIdentity{} &&
                    evidence.m_Baseline.m_Content == ContentFingerprint{};
            const bool bCandidateTupleValid = evidence.m_Candidate.m_bPresent &&
                evidence.m_Candidate.m_Volume.IsValid() &&
                evidence.m_Candidate.m_File.IsValid() &&
                evidence.m_Candidate.m_Content.IsValid() &&
                evidence.m_Candidate.m_File.m_Volume ==
                    evidence.m_Candidate.m_Volume;
            return evidence.m_Baseline.m_bPresent == bReplaceExisting &&
                bBaselineTupleValid && bCandidateTupleValid &&
                evidence.m_Baseline.m_Volume == evidence.m_Candidate.m_Volume &&
                evidence.m_Baseline.m_CanonicalPath == evidence.m_TargetPath &&
                evidence.m_Candidate.m_CanonicalPath == evidence.m_CandidatePath;
        }

        [[nodiscard]] SerializedRecordHeader SerializeRecordHeader(
            AtomicFileOperation operation,
            const AtomicFileEvidence& evidence)
        {
            if (!IsValidRecordHeaderSemantics(operation, evidence))
            {
                return SerializedRecordHeader{
                    .m_Failure = RecordSerializeFailure::InvalidEvidence,
                };
            }
            if (evidence.m_BackendName.size() > 1024u ||
                evidence.m_BackendName.size() >
                    static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
            {
                return SerializedRecordHeader{
                    .m_Failure = RecordSerializeFailure::Limits,
                };
            }

            std::array<std::string, AtomicRecordMaxRoles> rolePaths;
            const std::array<const std::filesystem::path*, AtomicRecordMaxRoles>
                sourceRolePaths = {
                    &evidence.m_RecordPath,
                    &evidence.m_TargetPath,
                    &evidence.m_CandidatePath,
                    &evidence.m_BackupPath,
                };
            for (std::size_t index = 0; index < rolePaths.size(); ++index)
            {
                const RecordSerializeFailure failure =
                    EncodeRecordPath(*sourceRolePaths[index], rolePaths[index]);
                if (failure != RecordSerializeFailure::None)
                {
                    return SerializedRecordHeader{.m_Failure = failure};
                }
            }
            std::string baselinePath;
            std::string candidateSnapshotPath;
            const RecordSerializeFailure baselinePathFailure =
                EncodeRecordPath(evidence.m_Baseline.m_CanonicalPath, baselinePath);
            if (baselinePathFailure != RecordSerializeFailure::None)
            {
                return SerializedRecordHeader{.m_Failure = baselinePathFailure};
            }
            const RecordSerializeFailure candidatePathFailure =
                EncodeRecordPath(
                    evidence.m_Candidate.m_CanonicalPath,
                    candidateSnapshotPath);
            if (candidatePathFailure != RecordSerializeFailure::None)
            {
                return SerializedRecordHeader{.m_Failure = candidatePathFailure};
            }

            std::string payload;
            payload.reserve(512);
            AppendGuid(payload, evidence.m_OperationId);
            payload.push_back(static_cast<char>(operation));
            AppendString(payload, evidence.m_BackendName);
            AppendUint32(payload, 4);
            payload.push_back(static_cast<char>(AtomicPathRole::Target));
            AppendString(
                payload,
                rolePaths[static_cast<std::size_t>(AtomicPathRole::Target)]);
            payload.push_back(static_cast<char>(AtomicPathRole::Candidate));
            AppendString(
                payload,
                rolePaths[static_cast<std::size_t>(AtomicPathRole::Candidate)]);
            payload.push_back(static_cast<char>(AtomicPathRole::Backup));
            AppendString(
                payload,
                rolePaths[static_cast<std::size_t>(AtomicPathRole::Backup)]);
            payload.push_back(static_cast<char>(AtomicPathRole::Record));
            AppendString(
                payload,
                rolePaths[static_cast<std::size_t>(AtomicPathRole::Record)]);
            AppendSnapshot(payload, evidence.m_Baseline, baselinePath);
            AppendSnapshot(payload, evidence.m_Candidate, candidateSnapshotPath);

            constexpr std::size_t FixedHeaderBytes = 16u;
            constexpr std::size_t ChecksumBytes = 32u;
            if (payload.size() >
                    static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) ||
                payload.size() > MaximumRecordBytes - FixedHeaderBytes - ChecksumBytes)
            {
                return SerializedRecordHeader{
                    .m_Failure = RecordSerializeFailure::Limits,
                };
            }

            std::string record("ANTAFW1\0", 8);
            AppendUint32(record, 1);
            AppendUint32(record, static_cast<std::uint32_t>(payload.size()));
            record.append(payload);
            const ContentFingerprint checksum =
                AtomicFileWriter::ComputeFingerprint(record);
            AppendBytes(record, checksum.m_Sha256);
            if (record.size() > MaximumRecordBytes)
            {
                return SerializedRecordHeader{
                    .m_Failure = RecordSerializeFailure::Limits,
                };
            }
            return SerializedRecordHeader{
                .m_Bytes = std::move(record),
            };
        }

        enum class RecordParseFailure : std::uint8_t
        {
            None,
            Corrupt,
            Limits,
        };

        struct ParsedRecord final
        {
            AtomicFileOperation m_Operation = AtomicFileOperation::ReplaceExisting;
            AtomicFileEvidence m_Evidence;
            std::array<std::string, AtomicRecordMaxRoles> m_RolePathUtf8;
            bool m_bHasCompleteOutcome = false;
            AtomicFileOutcome m_LastOutcome = AtomicFileOutcome::NotCommitted;
            AtomicFileError m_LastError = AtomicFileError::None;
            AtomicFilePhase m_LastPhase = AtomicFilePhase::PersistPreReplaceRecord;
            std::uint32_t m_LastNativeError = 0;
            std::uint32_t m_CompleteFrameCount = 0;
            std::size_t m_StablePrefixByteCount = 0;
        };

        class CheckedRecordCursor final
        {
        public:
            explicit CheckedRecordCursor(std::string_view bytes) noexcept
                : m_Bytes(bytes)
            {
            }

            [[nodiscard]] bool ReadByte(std::uint8_t& value) noexcept
            {
                if (Remaining() < 1)
                {
                    return false;
                }
                value = static_cast<std::uint8_t>(m_Bytes[m_Offset++]);
                return true;
            }

            [[nodiscard]] bool ReadUint32(std::uint32_t& value) noexcept
            {
                if (Remaining() < 4)
                {
                    return false;
                }
                value = 0;
                for (std::size_t byte = 0; byte < 4; ++byte)
                {
                    value |= static_cast<std::uint32_t>(
                                 static_cast<std::uint8_t>(m_Bytes[m_Offset + byte]))
                        << (byte * 8u);
                }
                m_Offset += 4;
                return true;
            }

            [[nodiscard]] bool ReadUint64(std::uint64_t& value) noexcept
            {
                if (Remaining() < 8)
                {
                    return false;
                }
                value = 0;
                for (std::size_t byte = 0; byte < 8; ++byte)
                {
                    value |= static_cast<std::uint64_t>(
                                 static_cast<std::uint8_t>(m_Bytes[m_Offset + byte]))
                        << (byte * 8u);
                }
                m_Offset += 8;
                return true;
            }

            [[nodiscard]] bool ReadBytes(std::span<std::uint8_t> output) noexcept
            {
                if (output.size() > Remaining())
                {
                    return false;
                }
                std::memcpy(output.data(), m_Bytes.data() + m_Offset, output.size());
                m_Offset += output.size();
                return true;
            }

            [[nodiscard]] bool ReadView(std::size_t count, std::string_view& output) noexcept
            {
                if (count > Remaining())
                {
                    return false;
                }
                output = m_Bytes.substr(m_Offset, count);
                m_Offset += count;
                return true;
            }

            [[nodiscard]] std::size_t Offset() const noexcept { return m_Offset; }
            [[nodiscard]] std::size_t Remaining() const noexcept
            {
                return m_Bytes.size() - m_Offset;
            }

        private:
            std::string_view m_Bytes;
            std::size_t m_Offset = 0;
        };

        [[nodiscard]] bool DecodeStrictUtf8Path(
            std::string_view encoded,
            std::filesystem::path& output)
        {
            if (encoded.find('\0') != std::string_view::npos)
            {
                return false;
            }
#if defined(_WIN32)
            if (encoded.empty())
            {
                output.clear();
                return true;
            }
            if (encoded.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            {
                return false;
            }
            const int required = ::MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                encoded.data(),
                static_cast<int>(encoded.size()),
                nullptr,
                0);
            if (required <= 0)
            {
                return false;
            }
            std::wstring wide(static_cast<std::size_t>(required), L'\0');
            if (::MultiByteToWideChar(
                    CP_UTF8,
                    MB_ERR_INVALID_CHARS,
                    encoded.data(),
                    static_cast<int>(encoded.size()),
                    wide.data(),
                    required) != required)
            {
                return false;
            }
            output = std::filesystem::path(std::move(wide));
#else
            output = std::filesystem::u8path(encoded);
#endif
            return true;
        }

        [[nodiscard]] RecordParseFailure ReadSerializedPath(
            CheckedRecordCursor& cursor,
            std::filesystem::path& output,
            std::string* exactUtf8 = nullptr)
        {
            std::uint32_t length = 0;
            if (!cursor.ReadUint32(length))
            {
                return RecordParseFailure::Corrupt;
            }
            if (length > MaximumSerializedPathBytes)
            {
                return RecordParseFailure::Limits;
            }
            std::string_view encoded;
            if (!cursor.ReadView(length, encoded) || !DecodeStrictUtf8Path(encoded, output))
            {
                return RecordParseFailure::Corrupt;
            }
            if (exactUtf8 != nullptr)
            {
                exactUtf8->assign(encoded);
            }
            return RecordParseFailure::None;
        }

        [[nodiscard]] RecordParseFailure ReadSnapshot(
            CheckedRecordCursor& cursor,
            FileSnapshotEvidence& output)
        {
            std::uint8_t present = 0;
            if (!cursor.ReadByte(present) || present > 1)
            {
                return RecordParseFailure::Corrupt;
            }
            output.m_bPresent = present != 0;
            const RecordParseFailure pathFailure =
                ReadSerializedPath(cursor, output.m_CanonicalPath);
            if (pathFailure != RecordParseFailure::None)
            {
                return pathFailure;
            }
            if (!cursor.ReadBytes(output.m_Volume.m_Value) ||
                !cursor.ReadBytes(output.m_File.m_Volume.m_Value) ||
                !cursor.ReadBytes(output.m_File.m_Value) ||
                !cursor.ReadUint64(output.m_Content.m_ByteCount) ||
                !cursor.ReadBytes(output.m_Content.m_Sha256))
            {
                return RecordParseFailure::Corrupt;
            }
            if (output.m_bPresent)
            {
                if (!output.m_Volume.IsValid() || !output.m_File.IsValid() ||
                    !output.m_Content.IsValid() ||
                    output.m_File.m_Volume != output.m_Volume)
                {
                    return RecordParseFailure::Corrupt;
                }
            }
            else if (output.m_File != FileIdentity{} ||
                     output.m_Content != ContentFingerprint{})
            {
                // Absence may retain its canonical leaf and proven volume, but
                // it must never smuggle a present-object identity or content
                // tuple into detached typed evidence.
                return RecordParseFailure::Corrupt;
            }
            return RecordParseFailure::None;
        }

        [[nodiscard]] bool IsValidRecordOutcomeFrame(
            AtomicFileOperation operation,
            AtomicFilePhase phase,
            AtomicFileOutcome outcome,
            AtomicFileError error) noexcept
        {
            if (phase != AtomicFilePhase::PersistObservedOutcome &&
                phase != AtomicFilePhase::Reconcile)
            {
                return false;
            }
            if (outcome == AtomicFileOutcome::Committed)
            {
                return error == AtomicFileError::None;
            }
            if (phase == AtomicFilePhase::PersistObservedOutcome)
            {
                return error != AtomicFileError::None;
            }
            if (outcome == AtomicFileOutcome::Indeterminate)
            {
                // The only error-free indeterminate frame is the durable
                // pre-mutation baseline-restore intent. Install-if-absent has
                // no baseline namespace restore and never emits that intent.
                return operation == AtomicFileOperation::ReplaceExisting &&
                    error == AtomicFileError::None;
            }
            return true;
        }

        [[nodiscard]] RecordParseFailure ParseRecord(
            std::string_view bytes,
            ParsedRecord& output)
        {
            if (bytes.size() > MaximumRecordBytes)
            {
                return RecordParseFailure::Limits;
            }
            constexpr std::size_t FixedHeaderBytes = 16;
            constexpr std::size_t ChecksumBytes = 32;
            if (bytes.size() < FixedHeaderBytes + ChecksumBytes ||
                bytes.substr(0, 8) != std::string_view("ANTAFW1\0", 8))
            {
                return RecordParseFailure::Corrupt;
            }

            CheckedRecordCursor root(bytes.substr(8));
            std::uint32_t version = 0;
            std::uint32_t payloadLength = 0;
            if (!root.ReadUint32(version) || !root.ReadUint32(payloadLength) || version != 1)
            {
                return RecordParseFailure::Corrupt;
            }
            if (payloadLength > MaximumRecordBytes ||
                static_cast<std::size_t>(payloadLength) >
                    bytes.size() - FixedHeaderBytes - ChecksumBytes)
            {
                return payloadLength > MaximumRecordBytes
                    ? RecordParseFailure::Limits
                    : RecordParseFailure::Corrupt;
            }
            const std::size_t checksumOffset =
                FixedHeaderBytes + static_cast<std::size_t>(payloadLength);
            const ContentFingerprint headerChecksum =
                AtomicFileWriter::ComputeFingerprint(bytes.substr(0, checksumOffset));
            if (std::memcmp(
                    headerChecksum.m_Sha256.data(),
                    bytes.data() + checksumOffset,
                    ChecksumBytes) != 0)
            {
                return RecordParseFailure::Corrupt;
            }

            CheckedRecordCursor payload(
                bytes.substr(FixedHeaderBytes, static_cast<std::size_t>(payloadLength)));
            if (!payload.ReadUint32(output.m_Evidence.m_OperationId.m_A) ||
                !payload.ReadUint32(output.m_Evidence.m_OperationId.m_B) ||
                !payload.ReadUint32(output.m_Evidence.m_OperationId.m_C) ||
                !payload.ReadUint32(output.m_Evidence.m_OperationId.m_D) ||
                output.m_Evidence.m_OperationId.IsZero())
            {
                return RecordParseFailure::Corrupt;
            }
            std::uint8_t operation = 0;
            if (!payload.ReadByte(operation) || operation >
                    static_cast<std::uint8_t>(AtomicFileOperation::InstallIfAbsent))
            {
                return RecordParseFailure::Corrupt;
            }
            output.m_Operation = static_cast<AtomicFileOperation>(operation);

            std::uint32_t backendLength = 0;
            std::string_view backend;
            if (!payload.ReadUint32(backendLength) || backendLength > 1024 ||
                !payload.ReadView(backendLength, backend))
            {
                return backendLength > 1024
                    ? RecordParseFailure::Limits
                    : RecordParseFailure::Corrupt;
            }
            output.m_Evidence.m_BackendName.assign(backend);

            std::uint32_t roleCount = 0;
            if (!payload.ReadUint32(roleCount))
            {
                return RecordParseFailure::Corrupt;
            }
            if (roleCount > 4)
            {
                return RecordParseFailure::Limits;
            }
            if (roleCount != 4)
            {
                return RecordParseFailure::Corrupt;
            }
            std::array<bool, 4> seenRoles{};
            for (std::uint32_t index = 0; index < roleCount; ++index)
            {
                std::uint8_t roleValue = 0;
                if (!payload.ReadByte(roleValue))
                {
                    return RecordParseFailure::Corrupt;
                }
                if (roleValue > static_cast<std::uint8_t>(AtomicPathRole::Backup))
                {
                    return RecordParseFailure::Limits;
                }
                const std::size_t roleIndex = static_cast<std::size_t>(roleValue);
                if (seenRoles[roleIndex])
                {
                    return RecordParseFailure::Corrupt;
                }
                seenRoles[roleIndex] = true;
                std::filesystem::path* rolePath = nullptr;
                switch (static_cast<AtomicPathRole>(roleValue))
                {
                case AtomicPathRole::Record:
                    rolePath = &output.m_Evidence.m_RecordPath;
                    break;
                case AtomicPathRole::Target:
                    rolePath = &output.m_Evidence.m_TargetPath;
                    break;
                case AtomicPathRole::Candidate:
                    rolePath = &output.m_Evidence.m_CandidatePath;
                    break;
                case AtomicPathRole::Backup:
                    rolePath = &output.m_Evidence.m_BackupPath;
                    break;
                }
                const RecordParseFailure pathFailure =
                    ReadSerializedPath(
                        payload,
                        *rolePath,
                        &output.m_RolePathUtf8[roleIndex]);
                if (pathFailure != RecordParseFailure::None)
                {
                    return pathFailure;
                }
            }
            const RecordParseFailure baselineFailure =
                ReadSnapshot(payload, output.m_Evidence.m_Baseline);
            if (baselineFailure != RecordParseFailure::None)
            {
                return baselineFailure;
            }
            const RecordParseFailure candidateFailure =
                ReadSnapshot(payload, output.m_Evidence.m_Candidate);
            if (candidateFailure != RecordParseFailure::None)
            {
                return candidateFailure;
            }
            if (payload.Remaining() != 0 || output.m_Evidence.m_TargetPath.empty() ||
                output.m_Evidence.m_CandidatePath.empty() ||
                output.m_Evidence.m_BackupPath.empty() ||
                output.m_Evidence.m_RecordPath.empty())
            {
                return RecordParseFailure::Corrupt;
            }
            if (!IsValidRecordHeaderSemantics(
                    output.m_Operation,
                    output.m_Evidence))
            {
                return RecordParseFailure::Corrupt;
            }

            std::size_t offset = checksumOffset + ChecksumBytes;
            std::size_t frameCount = 0;
            while (offset < bytes.size())
            {
                if (bytes.size() - offset < 8)
                {
                    break;
                }
                if (bytes.substr(offset, 4) != "AFRM")
                {
                    return RecordParseFailure::Corrupt;
                }
                CheckedRecordCursor frameHeader(bytes.substr(offset + 4, 4));
                std::uint32_t framePayloadLength = 0;
                if (!frameHeader.ReadUint32(framePayloadLength))
                {
                    return RecordParseFailure::Corrupt;
                }
                if (framePayloadLength > MaximumRecordBytes)
                {
                    return RecordParseFailure::Limits;
                }
                const std::size_t framePrefixLength =
                    8u + static_cast<std::size_t>(framePayloadLength);
                if (framePrefixLength > bytes.size() - offset ||
                    ChecksumBytes > bytes.size() - offset - framePrefixLength)
                {
                    break;
                }
                ++frameCount;
                if (frameCount > MaximumRecordFrames)
                {
                    return RecordParseFailure::Limits;
                }
                if (framePayloadLength != 7)
                {
                    return RecordParseFailure::Corrupt;
                }
                const ContentFingerprint frameChecksum =
                    AtomicFileWriter::ComputeFingerprint(
                        bytes.substr(offset, framePrefixLength));
                if (std::memcmp(
                        frameChecksum.m_Sha256.data(),
                        bytes.data() + offset + framePrefixLength,
                        ChecksumBytes) != 0)
                {
                    return RecordParseFailure::Corrupt;
                }
                CheckedRecordCursor framePayload(
                    bytes.substr(offset + 8, framePayloadLength));
                std::uint8_t phase = 0;
                std::uint8_t outcome = 0;
                std::uint8_t error = 0;
                if (!framePayload.ReadByte(phase) || !framePayload.ReadByte(outcome) ||
                    !framePayload.ReadByte(error) ||
                    !framePayload.ReadUint32(output.m_LastNativeError) ||
                    phase > static_cast<std::uint8_t>(AtomicFilePhase::Cleanup) ||
                    outcome > static_cast<std::uint8_t>(AtomicFileOutcome::Indeterminate) ||
                    error > static_cast<std::uint8_t>(AtomicFileError::ResourceExhausted))
                {
                    return RecordParseFailure::Corrupt;
                }
                const AtomicFilePhase parsedPhase =
                    static_cast<AtomicFilePhase>(phase);
                const AtomicFileOutcome parsedOutcome =
                    static_cast<AtomicFileOutcome>(outcome);
                const AtomicFileError parsedError =
                    static_cast<AtomicFileError>(error);
                if (!IsValidRecordOutcomeFrame(
                        output.m_Operation,
                        parsedPhase,
                        parsedOutcome,
                        parsedError))
                {
                    return RecordParseFailure::Corrupt;
                }
                output.m_bHasCompleteOutcome = true;
                output.m_CompleteFrameCount = static_cast<std::uint32_t>(frameCount);
                output.m_LastPhase = parsedPhase;
                output.m_LastOutcome = parsedOutcome;
                output.m_LastError = parsedError;
                offset += framePrefixLength + ChecksumBytes;
            }
            output.m_StablePrefixByteCount = offset;
            return RecordParseFailure::None;
        }

#if defined(_WIN32)
        [[nodiscard]] NativeFailure WriteAll(HANDLE handle, std::string_view bytes)
        {
            std::size_t offset = 0;
            while (offset < bytes.size())
            {
                const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
                    bytes.size() - offset,
                    std::numeric_limits<DWORD>::max()));
                DWORD written = 0;
                if (::WriteFile(
                        handle,
                        bytes.data() + offset,
                        requested,
                        &written,
                        nullptr) == 0 ||
                    written == 0)
                {
                    DWORD error = ::GetLastError();
                    if (error == ERROR_SUCCESS)
                    {
                        error = ERROR_WRITE_FAULT;
                    }
                    return MakeNativeFailure("could not write atomic file", error);
                }
                offset += static_cast<std::size_t>(written);
            }
            return {};
        }

        [[nodiscard]] std::optional<NativeFileHandle> CreateExclusiveFile(
            const std::filesystem::path& path,
            DWORD attributes,
            std::uint32_t& nativeError) noexcept
        {
            NativeFileHandle handle(::CreateFileW(
                path.c_str(),
                GENERIC_WRITE | DELETE,
                0,
                nullptr,
                CREATE_NEW,
                attributes,
                nullptr));
            if (!handle.IsValid())
            {
                nativeError = ::GetLastError();
                return std::nullopt;
            }
            nativeError = ERROR_SUCCESS;
            return handle;
        }

        [[nodiscard]] bool MarkDeleteByHandle(HANDLE handle) noexcept
        {
            FILE_DISPOSITION_INFO_EX disposition{
                .Flags = FILE_DISPOSITION_FLAG_DELETE |
                    FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
                    FILE_DISPOSITION_FLAG_FORCE_IMAGE_SECTION_CHECK,
            };
            return ::SetFileInformationByHandle(
                       handle,
                       FileDispositionInfoEx,
                       &disposition,
                       sizeof(disposition)) != 0;
        }

        [[nodiscard]] std::string SerializeOutcomeFrame(
            AtomicFileOutcome outcome,
            AtomicFileError error,
            AtomicFilePhase phase,
            std::uint32_t nativeError)
        {
            std::string payload;
            payload.push_back(static_cast<char>(phase));
            payload.push_back(static_cast<char>(outcome));
            payload.push_back(static_cast<char>(error));
            AppendUint32(payload, nativeError);

            std::string frame("AFRM", 4);
            AppendUint32(frame, static_cast<std::uint32_t>(payload.size()));
            frame.append(payload);
            const ContentFingerprint checksum =
                AtomicFileWriter::ComputeFingerprint(frame);
            AppendBytes(frame, checksum.m_Sha256);
            return frame;
        }

        struct AppendFrameResult final
        {
            bool m_bSuccess = false;
            FileSnapshotEvidence m_RecordSnapshot;
            NativeFailure m_Failure;
        };

        [[nodiscard]] AppendFrameResult AppendOutcomeFrame(
            NativeFileHandle& handle,
            const FileSnapshotEvidence& expectedRecord,
            AtomicFileOutcome outcome,
            AtomicFileError error,
            AtomicFilePhase phase,
            std::uint32_t nativeError)
        {
            SnapshotResult before = CaptureSnapshotFromHandle(handle.Get());
            if (!before.m_bSuccess || before.m_Evidence.m_File != expectedRecord.m_File ||
                before.m_Evidence.m_Content != expectedRecord.m_Content)
            {
                return AppendFrameResult{
                    .m_Failure = NativeFailure{
                        .m_Reason = "durable atomic-file record was substituted before append",
                    },
                };
            }

            const std::optional<FileIdentity> openedIdentity = QueryFileIdentity(handle.Get());
            if (!openedIdentity.has_value() || *openedIdentity != expectedRecord.m_File)
            {
                return AppendFrameResult{
                    .m_Failure = NativeFailure{
                        .m_Reason = "durable atomic-file record identity changed before append",
                    },
                };
            }

            const std::string frame =
                SerializeOutcomeFrame(outcome, error, phase, nativeError);
            LARGE_INTEGER end{};
            if (::SetFilePointerEx(handle.Get(), end, nullptr, FILE_END) == 0)
            {
                return AppendFrameResult{
                    .m_Failure = MakeNativeFailure(
                        "could not seek retained durable record for append",
                        ::GetLastError()),
                };
            }
            const NativeFailure writeFailure = WriteAll(handle.Get(), frame);
            if (!writeFailure.m_Reason.empty())
            {
                return AppendFrameResult{.m_Failure = writeFailure};
            }
            if (::FlushFileBuffers(handle.Get()) == 0)
            {
                return AppendFrameResult{
                    .m_Failure = MakeNativeFailure(
                        "could not flush durable atomic-file outcome",
                        ::GetLastError()),
                };
            }
            SnapshotResult after = CaptureSnapshotFromHandle(handle.Get());
            if (!after.m_bSuccess || after.m_Evidence.m_File != expectedRecord.m_File)
            {
                return AppendFrameResult{
                    .m_Failure = after.m_bSuccess
                        ? NativeFailure{.m_Reason = "durable record identity changed after append"}
                        : after.m_Failure,
                };
            }
            return AppendFrameResult{
                .m_bSuccess = true,
                .m_RecordSnapshot = after.m_Evidence,
            };
        }
#endif
    }

    struct PreparedAtomicFile::Impl final
    {
        AtomicFileEvidence m_Evidence;
        AtomicFileOperation m_Operation = AtomicFileOperation::ReplaceExisting;
        AtomicFileTestHooks m_TestHooks;
        FileSnapshotEvidence m_RecordSnapshot;
        AtomicFileResult m_PreNamespaceFailure;
        AtomicFileResult m_PostNamespaceIndeterminateFailure;
        AtomicFileResult m_PostNamespaceNotCommittedFailure;
        AtomicFileResult m_PostNamespaceCommittedFailure;
#if defined(_WIN32)
        NativeFileHandle m_BaselineHandle;
        NativeFileHandle m_BackupHandle;
        NativeFileHandle m_InstallCandidateHandle;
        NativeFileHandle m_InstallTargetParentHandle;
        NativeFileHandle m_RecordHandle;
#endif
        bool m_bOwnsCandidate = false;
        bool m_bOwnsBackup = false;
        bool m_bOwnsRecord = false;
        bool m_bCleanupAttempted = false;

        void CleanupOwnedEvidence() noexcept
        {
            if (m_bCleanupAttempted)
            {
                return;
            }
            m_bCleanupAttempted = true;
#if defined(_WIN32)
            m_InstallCandidateHandle = NativeFileHandle{};
            m_InstallTargetParentHandle = NativeFileHandle{};
            const bool bCandidateRemoved =
                !m_bOwnsCandidate ||
                DeleteExactFile(m_Evidence.m_CandidatePath, m_Evidence.m_Candidate);
            const bool bBackupRemoved =
                !m_bOwnsBackup ||
                DeleteExactOpenHandle(
                    m_BackupHandle,
                    m_Evidence.m_Baseline,
                    m_Evidence.m_BackupPath);
            if (bCandidateRemoved)
            {
                m_bOwnsCandidate = false;
            }
            if (bBackupRemoved)
            {
                m_bOwnsBackup = false;
            }
            if (bCandidateRemoved && bBackupRemoved)
            {
                if (m_bOwnsRecord &&
                    DeleteExactOpenHandle(
                        m_RecordHandle,
                        m_RecordSnapshot,
                        m_Evidence.m_RecordPath))
                {
                    m_bOwnsRecord = false;
                }
            }
            if (m_bOwnsRecord)
            {
                m_RecordHandle = NativeFileHandle{};
            }
            if (m_bOwnsBackup)
            {
                m_BackupHandle = NativeFileHandle{};
            }
#endif
        }

        ~Impl()
        {
            CleanupOwnedEvidence();
        }
    };

    static_assert(std::is_nothrow_move_constructible_v<AtomicFileResult>);
    static_assert(std::is_nothrow_move_constructible_v<AtomicFileCommitResult>);
    static_assert(std::is_nothrow_move_assignable_v<FileSnapshotEvidence>);

    struct AuthorizedAtomicPath::Impl final
    {
        AtomicPathAuthorizationView m_View;
        AtomicFileTestFault m_TestFault = AtomicFileTestFault::None;
#if defined(_WIN32)
        NativeFileHandle m_Handle;
#endif
    };

    struct AtomicRecordManifestProjection::Impl final
    {
        Ant::Guid m_OperationId;
        AtomicFileOperation m_Operation = AtomicFileOperation::ReplaceExisting;
        AtomicFilePhase m_LastCompletePhase = AtomicFilePhase::ProbeBackend;
        std::uint32_t m_CompleteFrameCount = 0;
        VolumeIdentity m_RecordVolume;
        FileIdentity m_RecordFile;
        ContentFingerprint m_RecordContent;
        ContentFingerprint m_CompletePrefixEvidence;
        std::optional<AtomicFileOutcome> m_ObservedOutcome;
        std::vector<AtomicRecordRoleProjection> m_Roles;
        std::vector<std::uint8_t> m_StablePrefixBytes;
        bool m_bInjectCopyBadAlloc = false;
    };

    AtomicRecordManifestProjection::AtomicRecordManifestProjection() noexcept = default;

    AtomicRecordManifestProjection::AtomicRecordManifestProjection(
        Ant::UniquePtr<Impl> impl) noexcept
        : m_Impl(std::move(impl))
    {
    }

    AtomicRecordManifestProjection::AtomicRecordManifestProjection(
        const AtomicRecordManifestProjection& other)
    {
        if (other.m_Impl != nullptr && other.m_Impl->m_bInjectCopyBadAlloc)
        {
            throw std::bad_alloc();
        }
        if (other.m_Impl != nullptr)
        {
            m_Impl = Ant::MakeUnique<Impl>(*other.m_Impl);
        }
    }

    AtomicRecordManifestProjection& AtomicRecordManifestProjection::operator=(
        const AtomicRecordManifestProjection& other)
    {
        AtomicRecordManifestProjection copy(other);
        m_Impl = std::move(copy.m_Impl);
        return *this;
    }

    AtomicRecordManifestProjection::AtomicRecordManifestProjection(
        AtomicRecordManifestProjection&& other) noexcept = default;

    AtomicRecordManifestProjection& AtomicRecordManifestProjection::operator=(
        AtomicRecordManifestProjection&& other) noexcept = default;

    AtomicRecordManifestProjection::~AtomicRecordManifestProjection() = default;

    bool AtomicRecordManifestProjection::IsValid() const noexcept { return m_Impl != nullptr; }
    Ant::Guid AtomicRecordManifestProjection::GetOperationId() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_OperationId : Ant::Guid{};
    }
    AtomicFileOperation AtomicRecordManifestProjection::GetOperation() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_Operation : AtomicFileOperation::ReplaceExisting;
    }
    AtomicFilePhase AtomicRecordManifestProjection::GetLastCompletePhase() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_LastCompletePhase : AtomicFilePhase::ProbeBackend;
    }
    std::uint32_t AtomicRecordManifestProjection::GetCompleteFrameCount() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_CompleteFrameCount : 0;
    }
    VolumeIdentity AtomicRecordManifestProjection::GetRecordVolumeIdentity() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_RecordVolume : VolumeIdentity{};
    }
    FileIdentity AtomicRecordManifestProjection::GetRecordFileIdentity() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_RecordFile : FileIdentity{};
    }
    ContentFingerprint AtomicRecordManifestProjection::GetRecordSnapshotContent() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_RecordContent : ContentFingerprint{};
    }
    ContentFingerprint AtomicRecordManifestProjection::GetCompletePrefixEvidence() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_CompletePrefixEvidence : ContentFingerprint{};
    }
    std::optional<AtomicFileOutcome> AtomicRecordManifestProjection::GetObservedOutcome() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_ObservedOutcome : std::nullopt;
    }
    std::span<const AtomicRecordRoleProjection> AtomicRecordManifestProjection::GetRoles() const noexcept
    {
        return m_Impl != nullptr
            ? std::span<const AtomicRecordRoleProjection>(m_Impl->m_Roles)
            : std::span<const AtomicRecordRoleProjection>{};
    }
    std::span<const std::uint8_t> AtomicRecordManifestProjection::GetStablePrefixBytes() const noexcept
    {
        return m_Impl != nullptr
            ? std::span<const std::uint8_t>(m_Impl->m_StablePrefixBytes)
            : std::span<const std::uint8_t>{};
    }

    AuthorizedAtomicPath::AuthorizedAtomicPath() noexcept = default;

    AuthorizedAtomicPath::AuthorizedAtomicPath(Ant::UniquePtr<Impl> impl) noexcept
        : m_Impl(std::move(impl))
    {
    }

    AuthorizedAtomicPath::AuthorizedAtomicPath(AuthorizedAtomicPath&& other) noexcept = default;

    AuthorizedAtomicPath& AuthorizedAtomicPath::operator=(AuthorizedAtomicPath&& other) noexcept = default;

    AuthorizedAtomicPath::~AuthorizedAtomicPath() = default;

    bool AuthorizedAtomicPath::IsValid() const noexcept
    {
        return m_Impl != nullptr;
    }

    const AtomicPathAuthorizationView& AuthorizedAtomicPath::GetView() const noexcept
    {
        static const AtomicPathAuthorizationView EmptyView;
        return m_Impl != nullptr ? m_Impl->m_View : EmptyView;
    }

    void AuthorizedAtomicPath::Reset() noexcept
    {
        m_Impl.reset();
    }

    struct InspectedAtomicRecordManifest::Impl final
    {
        Ant::Guid m_OperationId;
        AtomicFileOperation m_Operation = AtomicFileOperation::ReplaceExisting;
        AtomicFileEvidence m_Evidence;
        FileSnapshotEvidence m_RecordSnapshot;
        AuthorizedAtomicPath m_Record;
        bool m_bHasCompleteOutcome = false;
        AtomicFileOutcome m_LastOutcome = AtomicFileOutcome::NotCommitted;
        AtomicFileError m_LastError = AtomicFileError::None;
        AtomicFilePhase m_LastPhase = AtomicFilePhase::PersistPreReplaceRecord;
        std::uint32_t m_LastNativeError = 0;
        std::uint32_t m_CompleteFrameCount = 0;
        std::vector<std::uint8_t> m_StablePrefixBytes;
        std::array<std::string, AtomicRecordMaxRoles> m_RolePathUtf8;
        AtomicFileTestFault m_TestFault = AtomicFileTestFault::None;
        mutable bool m_bProjectionFaultConsumed = false;
    };

    InspectedAtomicRecordManifest::InspectedAtomicRecordManifest() noexcept = default;

    InspectedAtomicRecordManifest::InspectedAtomicRecordManifest(
        Ant::UniquePtr<Impl> impl) noexcept
        : m_Impl(std::move(impl))
    {
    }

    InspectedAtomicRecordManifest::InspectedAtomicRecordManifest(
        InspectedAtomicRecordManifest&& other) noexcept = default;

    InspectedAtomicRecordManifest& InspectedAtomicRecordManifest::operator=(
        InspectedAtomicRecordManifest&& other) noexcept = default;

    InspectedAtomicRecordManifest::~InspectedAtomicRecordManifest() = default;

    bool InspectedAtomicRecordManifest::IsValid() const noexcept
    {
        return m_Impl != nullptr;
    }

    Ant::Guid InspectedAtomicRecordManifest::GetOperationId() const noexcept
    {
        return m_Impl != nullptr ? m_Impl->m_OperationId : Ant::Guid{};
    }

    AtomicFileOperation InspectedAtomicRecordManifest::GetOperation() const noexcept
    {
        return m_Impl != nullptr
            ? m_Impl->m_Operation
            : AtomicFileOperation::ReplaceExisting;
    }

    const AtomicFileEvidence& InspectedAtomicRecordManifest::GetEvidence() const noexcept
    {
        static const AtomicFileEvidence EmptyEvidence;
        return m_Impl != nullptr ? m_Impl->m_Evidence : EmptyEvidence;
    }

    const FileSnapshotEvidence& InspectedAtomicRecordManifest::GetRecordSnapshot() const noexcept
    {
        static const FileSnapshotEvidence EmptySnapshot;
        return m_Impl != nullptr ? m_Impl->m_RecordSnapshot : EmptySnapshot;
    }

    void InspectedAtomicRecordManifest::Reset() noexcept
    {
        m_Impl.reset();
    }

    AtomicRecordManifestProjectionResult
    InspectedAtomicRecordManifest::CopyDetachedProjection() const
    {
        auto resourceFailureWithoutAllocation = []() noexcept {
            AtomicFileResult result;
            result.m_Outcome = AtomicFileOutcome::NotCommitted;
            result.m_Error = AtomicFileError::ResourceExhausted;
            result.m_Phase = AtomicFilePhase::Reconcile;
            return Ant::Failure<AtomicRecordManifestProjection, AtomicFileResult>(
                std::move(result));
        };
        try
        {
        auto fail = [&](AtomicFileError error, std::string reason) {
            if (m_Impl != nullptr && !m_Impl->m_bProjectionFaultConsumed &&
                m_Impl->m_TestFault ==
                    AtomicFileTestFault::ProjectionFailureResultResourceExhausted)
            {
                m_Impl->m_bProjectionFaultConsumed = true;
                throw std::bad_alloc{};
            }
            return Ant::Failure<AtomicRecordManifestProjection, AtomicFileResult>(MakeResult(
                AtomicFileOutcome::NotCommitted,
                error,
                AtomicFilePhase::Reconcile,
                std::move(reason),
                m_Impl != nullptr ? m_Impl->m_Evidence : AtomicFileEvidence{}));
        };
        if (m_Impl == nullptr)
        {
            return fail(AtomicFileError::Conflict, "inspected manifest is empty");
        }
        if (!m_Impl->m_bProjectionFaultConsumed &&
            m_Impl->m_TestFault == AtomicFileTestFault::ProjectionLimitsExceeded)
        {
            m_Impl->m_bProjectionFaultConsumed = true;
            return fail(
                AtomicFileError::RecordLimitsExceeded,
                "injected manifest projection logical bound failure");
        }
        if (!m_Impl->m_bProjectionFaultConsumed &&
            m_Impl->m_TestFault == AtomicFileTestFault::ProjectionResourceExhausted)
        {
            m_Impl->m_bProjectionFaultConsumed = true;
            return fail(
                AtomicFileError::ResourceExhausted,
                "injected manifest projection allocation failure");
        }
        if (!m_Impl->m_bProjectionFaultConsumed &&
            m_Impl->m_TestFault ==
                AtomicFileTestFault::ProjectionFailureResultResourceExhausted)
        {
            return fail(
                AtomicFileError::ResourceExhausted,
                "injected manifest projection failure-result allocation failure");
        }
        try
        {
            const std::size_t stablePrefixByteCount =
                m_Impl->m_StablePrefixBytes.size();
            const std::uint32_t completeFrameCount =
                m_Impl->m_CompleteFrameCount;
            if (m_Impl->m_StablePrefixBytes.size() >
                    AtomicRecordMaxProjectionStableBytes ||
                stablePrefixByteCount > AtomicRecordMaxProjectionStableBytes ||
                completeFrameCount > AtomicRecordMaxCompleteFrames)
            {
                return fail(
                    AtomicFileError::RecordLimitsExceeded,
                    "manifest projection exceeds stable-prefix or frame limits");
            }
            const bool bInjectExactAggregateBounds =
                !m_Impl->m_bProjectionFaultConsumed &&
                m_Impl->m_TestFault ==
                    AtomicFileTestFault::ProjectionExactAggregateBounds;
            const bool bInjectAggregateLimitsExceeded =
                !m_Impl->m_bProjectionFaultConsumed &&
                m_Impl->m_TestFault ==
                    AtomicFileTestFault::ProjectionAggregateLimitsExceeded;
            std::array<std::size_t, AtomicRecordMaxRoles> pathSizes = {
                m_Impl->m_RolePathUtf8[
                    static_cast<std::size_t>(AtomicPathRole::Record)].size(),
                m_Impl->m_RolePathUtf8[
                    static_cast<std::size_t>(AtomicPathRole::Target)].size(),
                m_Impl->m_RolePathUtf8[
                    static_cast<std::size_t>(AtomicPathRole::Candidate)].size(),
                m_Impl->m_RolePathUtf8[
                    static_cast<std::size_t>(AtomicPathRole::Backup)].size(),
            };
            if (bInjectExactAggregateBounds || bInjectAggregateLimitsExceeded)
            {
                pathSizes.fill(AtomicRecordMaxPathUtf8Bytes);
                m_Impl->m_bProjectionFaultConsumed = true;
            }
            std::size_t totalPathBytes =
                bInjectAggregateLimitsExceeded ? 1u : 0u;
            for (const std::size_t pathSize : pathSizes)
            {
                if (pathSize > AtomicRecordMaxPathUtf8Bytes ||
                    pathSize > AtomicRecordMaxProjectionPathBytes - totalPathBytes)
                {
                    return fail(
                        AtomicFileError::RecordLimitsExceeded,
                        "manifest projection exceeds path-copy limits");
                }
                totalPathBytes += pathSize;
            }
            std::array<std::string, AtomicRecordMaxRoles> projectedPaths =
                m_Impl->m_RolePathUtf8;
            if (bInjectExactAggregateBounds)
            {
                constexpr std::array<char, AtomicRecordMaxRoles> Fill = {
                    'r', 't', 'c', 'b'};
                for (std::size_t index = 0; index < projectedPaths.size(); ++index)
                {
                    projectedPaths[index].assign(
                        AtomicRecordMaxPathUtf8Bytes,
                        Fill[index]);
                }
            }
            bool bMaterializedSizesMatch = true;
            for (std::size_t index = 0; index < projectedPaths.size(); ++index)
            {
                bMaterializedSizesMatch = bMaterializedSizesMatch &&
                    projectedPaths[index].size() == pathSizes[index];
            }
            if (!bMaterializedSizesMatch)
            {
                return fail(
                    AtomicFileError::ResourceExhausted,
                    "manifest projection path materialization changed size");
            }
            Ant::UniquePtr<AtomicRecordManifestProjection::Impl> projection =
                Ant::MakeUnique<AtomicRecordManifestProjection::Impl>();
            projection->m_OperationId = m_Impl->m_OperationId;
            projection->m_Operation = m_Impl->m_Operation;
            projection->m_LastCompletePhase = m_Impl->m_bHasCompleteOutcome
                ? m_Impl->m_LastPhase
                : AtomicFilePhase::PersistPreReplaceRecord;
            projection->m_CompleteFrameCount = completeFrameCount;
            projection->m_RecordVolume = m_Impl->m_RecordSnapshot.m_Volume;
            projection->m_RecordFile = m_Impl->m_RecordSnapshot.m_File;
            projection->m_RecordContent = m_Impl->m_RecordSnapshot.m_Content;
            if (m_Impl->m_bHasCompleteOutcome)
            {
                projection->m_ObservedOutcome = m_Impl->m_LastOutcome;
            }
            projection->m_StablePrefixBytes = m_Impl->m_StablePrefixBytes;
            projection->m_bInjectCopyBadAlloc =
                m_Impl->m_TestFault == AtomicFileTestFault::ProjectionCopyBadAlloc;
            const std::string_view stableBytes(
                reinterpret_cast<const char*>(projection->m_StablePrefixBytes.data()),
                projection->m_StablePrefixBytes.size());
            projection->m_CompletePrefixEvidence =
                AtomicFileWriter::ComputeFingerprint(stableBytes);

            auto appendRole = [&](AtomicPathRole role,
                                  AtomicPathExpectedState expectedState,
                                  AtomicRecordRoleEvidenceRelation relation,
                                  std::string_view pathUtf8,
                                  const FileSnapshotEvidence* snapshot) {
                AtomicRecordRoleProjection value;
                value.m_Role = role;
                value.m_ExpectedState = expectedState;
                value.m_EvidenceRelation = relation;
                value.m_PathUtf8.assign(pathUtf8);
                if (snapshot != nullptr && snapshot->m_bPresent)
                {
                    value.m_ClaimedVolume = snapshot->m_Volume;
                    value.m_ClaimedFile = snapshot->m_File;
                    value.m_ClaimedContent = snapshot->m_Content;
                    value.m_bHasClaimedSnapshot = true;
                }
                projection->m_Roles.emplace_back(std::move(value));
            };
            projection->m_Roles.reserve(AtomicRecordMaxRoles);
            appendRole(
                AtomicPathRole::Record,
                AtomicPathExpectedState::ExistingRegularFile,
                AtomicRecordRoleEvidenceRelation::InspectedRecord,
                projectedPaths[static_cast<std::size_t>(AtomicPathRole::Record)],
                &m_Impl->m_RecordSnapshot);
            appendRole(
                AtomicPathRole::Target,
                m_Impl->m_Evidence.m_Baseline.m_bPresent
                    ? AtomicPathExpectedState::ExistingRegularFile
                    : AtomicPathExpectedState::AbsentLeaf,
                AtomicRecordRoleEvidenceRelation::BaselineTarget,
                projectedPaths[static_cast<std::size_t>(AtomicPathRole::Target)],
                &m_Impl->m_Evidence.m_Baseline);
            appendRole(
                AtomicPathRole::Candidate,
                AtomicPathExpectedState::ExistingRegularFile,
                AtomicRecordRoleEvidenceRelation::CandidateObject,
                projectedPaths[static_cast<std::size_t>(AtomicPathRole::Candidate)],
                &m_Impl->m_Evidence.m_Candidate);
            appendRole(
                AtomicPathRole::Backup,
                m_Impl->m_Evidence.m_Baseline.m_bPresent
                    ? AtomicPathExpectedState::ExistingRegularFile
                    : AtomicPathExpectedState::AbsentLeaf,
                AtomicRecordRoleEvidenceRelation::BackupExpectedBaseline,
                projectedPaths[static_cast<std::size_t>(AtomicPathRole::Backup)],
                &m_Impl->m_Evidence.m_Baseline);
            return Ant::Success<AtomicRecordManifestProjection, AtomicFileResult>(
                AtomicRecordManifestProjection(std::move(projection)));
        }
        catch (const std::bad_alloc&)
        {
            return fail(
                AtomicFileError::ResourceExhausted,
                "manifest projection allocation failed");
        }
        }
        catch (const std::bad_alloc&)
        {
            return resourceFailureWithoutAllocation();
        }
    }

    struct AuthorizedAtomicReconcile::Impl final
    {
        InspectedAtomicRecordManifest m_Manifest;
        std::vector<AuthorizedAtomicPath> m_Roles;
        AtomicFileResult m_PreMutationFailure;
        AtomicFileResult m_PostRestoreFailure;
        AtomicFileResult m_PostProofFailure;
    };

    AuthorizedAtomicReconcile::AuthorizedAtomicReconcile() noexcept = default;

    AuthorizedAtomicReconcile::AuthorizedAtomicReconcile(Ant::UniquePtr<Impl> impl) noexcept
        : m_Impl(std::move(impl))
    {
    }

    AuthorizedAtomicReconcile::AuthorizedAtomicReconcile(
        AuthorizedAtomicReconcile&& other) noexcept = default;

    AuthorizedAtomicReconcile& AuthorizedAtomicReconcile::operator=(
        AuthorizedAtomicReconcile&& other) noexcept = default;

    AuthorizedAtomicReconcile::~AuthorizedAtomicReconcile() = default;

    bool AuthorizedAtomicReconcile::IsValid() const noexcept
    {
        return m_Impl != nullptr;
    }

    struct ExactObjectRemovalCapability::Impl final
    {
        AtomicFileResult m_Result;
        bool m_bExecuted = false;
#if defined(_WIN32)
        NativeFileHandle m_Handle;
        FileIdentity m_ExpectedIdentity;
        ContentFingerprint m_ExpectedContent;
        std::filesystem::path m_ExpectedPath;
        std::vector<char> m_ReadBuffer;
        std::vector<wchar_t> m_FinalPathBuffer;
        AtomicFileTestFault m_TestFault = AtomicFileTestFault::None;
#endif
    };

    ExactObjectRemovalCapability::ExactObjectRemovalCapability() noexcept = default;

    ExactObjectRemovalCapability::ExactObjectRemovalCapability(
        Ant::UniquePtr<Impl> impl) noexcept
        : m_Impl(std::move(impl))
    {
    }

    ExactObjectRemovalCapability::ExactObjectRemovalCapability(
        ExactObjectRemovalCapability&& other) noexcept = default;

    ExactObjectRemovalCapability& ExactObjectRemovalCapability::operator=(
        ExactObjectRemovalCapability&& other) noexcept = default;

    ExactObjectRemovalCapability::~ExactObjectRemovalCapability() = default;

    bool ExactObjectRemovalCapability::IsValid() const noexcept
    {
        return m_Impl != nullptr;
    }

    const AtomicFileResult& ExactObjectRemovalCapability::Execute() noexcept
    {
        static const AtomicFileResult EmptyResult{
            .m_Outcome = AtomicFileOutcome::NotCommitted,
            .m_Error = AtomicFileError::IoFailure,
            .m_Phase = AtomicFilePhase::Cleanup,
        };
        if (m_Impl == nullptr)
        {
            return EmptyResult;
        }
        if (m_Impl->m_bExecuted)
        {
            return m_Impl->m_Result;
        }
        m_Impl->m_bExecuted = true;
#if defined(_WIN32)
        if (!m_Impl->m_Handle.IsValid())
        {
            return m_Impl->m_Result;
        }
        const bool bVerified = VerifyExactOpenHandleWithoutAllocation(
            m_Impl->m_Handle.Get(),
            m_Impl->m_ExpectedIdentity,
            m_Impl->m_ExpectedContent,
            m_Impl->m_ExpectedPath,
            m_Impl->m_ReadBuffer,
            m_Impl->m_FinalPathBuffer);
        if (!bVerified)
        {
            m_Impl->m_Result.m_Outcome = AtomicFileOutcome::NotCommitted;
            m_Impl->m_Result.m_Error = AtomicFileError::Conflict;
            m_Impl->m_Result.m_NativeError = 0;
            const std::uint32_t closeError =
                m_Impl->m_Handle.CloseWithoutAllocation();
            if (closeError != ERROR_SUCCESS)
            {
                m_Impl->m_Result.m_Error = AtomicFileError::IoFailure;
                m_Impl->m_Result.m_NativeError = closeError;
            }
            return m_Impl->m_Result;
        }
        const ExactDispositionResult disposition = DisposeExactOpenHandle(
            m_Impl->m_Handle,
            m_Impl->m_ExpectedPath,
            m_Impl->m_ExpectedIdentity,
            m_Impl->m_TestFault);
        if (!disposition.m_bRemoved)
        {
            m_Impl->m_Result.m_Outcome = AtomicFileOutcome::NotCommitted;
            m_Impl->m_Result.m_Error = AtomicFileError::IoFailure;
            m_Impl->m_Result.m_NativeError = disposition.m_NativeError;
            return m_Impl->m_Result;
        }
        m_Impl->m_Result.m_Outcome = AtomicFileOutcome::Committed;
        m_Impl->m_Result.m_Error = AtomicFileError::None;
        m_Impl->m_Result.m_NativeError = 0;
        m_Impl->m_Result.m_Reason.clear();
#endif
        return m_Impl->m_Result;
    }

    PreparedAtomicFile::PreparedAtomicFile(Ant::UniquePtr<Impl> impl) noexcept
        : m_Impl(std::move(impl))
    {
    }

    PreparedAtomicFile::PreparedAtomicFile(PreparedAtomicFile&& other) noexcept = default;

    PreparedAtomicFile& PreparedAtomicFile::operator=(PreparedAtomicFile&& other) noexcept = default;

    PreparedAtomicFile::~PreparedAtomicFile() = default;

    bool PreparedAtomicFile::IsValid() const noexcept
    {
        return m_Impl != nullptr;
    }

    const AtomicFileEvidence& PreparedAtomicFile::GetEvidence() const noexcept
    {
        static const AtomicFileEvidence EmptyEvidence;
        return m_Impl != nullptr ? m_Impl->m_Evidence : EmptyEvidence;
    }

    bool ContentFingerprint::IsValid() const noexcept
    {
        return HasNonZeroByte(m_Sha256);
    }

    std::string ContentFingerprint::ToHexString() const
    {
        return BytesToHex(m_Sha256);
    }

    bool VolumeIdentity::IsValid() const noexcept
    {
        return HasNonZeroByte(m_Value);
    }

    std::string VolumeIdentity::ToHexString() const
    {
        return BytesToHex(m_Value);
    }

    bool FileIdentity::IsValid() const noexcept
    {
        return m_Volume.IsValid() && HasNonZeroByte(m_Value);
    }

    std::string FileIdentity::ToHexString() const
    {
        return m_Volume.ToHexString() + ":" + BytesToHex(m_Value);
    }

    ContentFingerprint AtomicFileWriter::ComputeFingerprint(std::string_view bytes) noexcept
    {
        Sha256Hasher hash;
        hash.Update(std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(bytes.data()),
            bytes.size()));
        return ContentFingerprint{
            .m_ByteCount = static_cast<std::uint64_t>(bytes.size()),
            .m_Sha256 = hash.Finalize(),
        };
    }

    AtomicPathAuthorizationResult AtomicFileWriter::AuthorizePath(
        const AtomicPathAuthorizationRequest& request)
    {
        auto fail = [&](AtomicFileError error,
                        std::string reason,
                        std::uint32_t nativeError = 0) -> AtomicPathAuthorizationResult {
            AtomicFileEvidence evidence;
            evidence.m_TargetPath = request.m_Path;
            return Ant::Failure<AuthorizedAtomicPath, AtomicFileResult>(MakeResult(
                AtomicFileOutcome::NotCommitted,
                error,
                AtomicFilePhase::Reconcile,
                std::move(reason),
                evidence,
                nativeError));
        };
        if (!IsValidAtomicPathRole(request.m_Role) ||
            !IsValidAtomicPathExpectedState(request.m_ExpectedState) ||
            !IsValidAtomicPathPurpose(request.m_Purpose))
        {
            return fail(
                AtomicFileError::Conflict,
                "path authorization request contains an invalid role, state, or purpose");
        }
        if (request.m_Authorize == nullptr)
        {
            return fail(AtomicFileError::IoFailure, "path authorization callback is required");
        }
        if (request.m_Path.empty() || !IsSingleNormalizedLeaf(request.m_Path.filename()))
        {
            return fail(
                AtomicFileError::IoFailure,
                "authorized path must identify exactly one normalized leaf");
        }
#if !defined(_WIN32)
        return fail(
            AtomicFileError::UnsupportedAtomicReplace,
            "no proven handle-backed path authorization backend is available");
#else
        std::error_code absoluteError;
        const std::filesystem::path absolute =
            std::filesystem::absolute(request.m_Path, absoluteError);
        if (absoluteError)
        {
            return fail(
                AtomicFileError::IoFailure,
                "could not make authorization path absolute: " + absoluteError.message());
        }

        Ant::UniquePtr<AuthorizedAtomicPath::Impl> impl =
            Ant::MakeUnique<AuthorizedAtomicPath::Impl>();
        impl->m_TestFault = request.m_TestFault;
        impl->m_View.m_Role = request.m_Role;
        impl->m_View.m_ExpectedState = request.m_ExpectedState;
        impl->m_View.m_Purpose = request.m_Purpose;
        impl->m_View.m_NormalizedLeaf = PathToUtf8(absolute.filename());

        if (request.m_ExpectedState == AtomicPathExpectedState::ExistingRegularFile)
        {
            DWORD desiredAccess = GENERIC_READ | DELETE;
            if (request.m_Purpose == AtomicPathPurpose::RecordInspectionAndReconcile)
            {
                // Reconciliation may need to truncate a checksum-valid torn
                // tail before appending the next durable frame. SetEndOfFile
                // requires write-data access; append-only access is
                // intentionally insufficient for that recovery operation.
                desiredAccess |= GENERIC_WRITE;
            }
            NativeFileHandle handle(::CreateFileW(
                absolute.c_str(),
                desiredAccess,
                FILE_SHARE_READ,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT |
                    FILE_FLAG_SEQUENTIAL_SCAN,
                nullptr));
            if (!handle.IsValid())
            {
                const std::uint32_t nativeError = ::GetLastError();
                return fail(
                    AtomicFileError::IoFailure,
                    MakeNativeFailure("could not open authorized object", nativeError).m_Reason,
                    nativeError);
            }
            const HandleFacts facts = QueryHandleFacts(handle.Get());
            const std::optional<std::filesystem::path> canonical =
                QueryCanonicalPath(handle.Get());
            const std::optional<FileIdentity> identity = QueryFileIdentity(handle.Get());
            if (!facts.m_bSuccess || !facts.m_bRegularFile || facts.m_bReparsePoint ||
                !canonical.has_value() || !identity.has_value())
            {
                const std::string_view failureReason =
                    facts.m_FailureReason.empty()
                    ? std::string_view(
                          "authorized object is not a proven regular non-reparse file")
                    : facts.m_FailureReason;
                const NativeFailure factsFailure =
                    facts.m_NativeError != ERROR_SUCCESS
                    ? MakeNativeFailure(failureReason, facts.m_NativeError)
                    : NativeFailure{.m_Reason = std::string(failureReason)};
                return fail(
                    AtomicFileError::UnsupportedAtomicReplace,
                    factsFailure.m_Reason,
                    factsFailure.m_Code);
            }
            NativeFileHandle parentHandle(::CreateFileW(
                canonical->parent_path().c_str(),
                FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                nullptr));
            const std::optional<FileIdentity> parentIdentity = parentHandle.IsValid()
                ? QueryFileIdentity(parentHandle.Get())
                : std::nullopt;
            BackendProbe backend = ProbeDirectory(canonical->parent_path());
            if (!parentIdentity.has_value() || !backend.m_bSupported ||
                backend.m_Volume != identity->m_Volume)
            {
                return fail(
                    AtomicFileError::UnsupportedAtomicReplace,
                    backend.m_bSupported
                        ? "authorized object parent identity or volume could not be proven"
                        : backend.m_Failure.m_Reason,
                    backend.m_Failure.m_Code);
            }
            impl->m_View.m_CanonicalPath = *canonical;
            impl->m_View.m_CanonicalParentPath = canonical->parent_path();
            impl->m_View.m_Volume = identity->m_Volume;
            impl->m_View.m_File = *identity;
            impl->m_View.m_Parent = *parentIdentity;
            impl->m_View.m_bRegularFile = true;
            impl->m_View.m_bReparsePoint = false;
            impl->m_View.m_bSupportedBackend = true;
            impl->m_Handle = std::move(handle);
        }
        else
        {
            NativeFileHandle parentHandle(::CreateFileW(
                absolute.parent_path().c_str(),
                FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                nullptr));
            if (!parentHandle.IsValid())
            {
                const std::uint32_t nativeError = ::GetLastError();
                return fail(
                    AtomicFileError::IoFailure,
                    MakeNativeFailure(
                        "could not open authorized absent-leaf parent",
                        nativeError).m_Reason,
                    nativeError);
            }
            const HandleFacts facts = QueryHandleFacts(parentHandle.Get());
            const std::optional<std::filesystem::path> canonicalParent =
                QueryCanonicalPath(parentHandle.Get());
            const std::optional<FileIdentity> parentIdentity =
                QueryFileIdentity(parentHandle.Get());
            BackendProbe backend = ProbeDirectory(absolute.parent_path());
            if (!facts.m_bSuccess || facts.m_bReparsePoint ||
                (facts.m_Attributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
                !canonicalParent.has_value() || !parentIdentity.has_value() ||
                !backend.m_bSupported || backend.m_Volume != parentIdentity->m_Volume)
            {
                return fail(
                    AtomicFileError::UnsupportedAtomicReplace,
                    backend.m_bSupported
                        ? "authorized absent-leaf parent is not a proven local directory"
                        : backend.m_Failure.m_Reason,
                    backend.m_Failure.m_Code);
            }
            RelativeOpenResult relative = OpenRelativeExisting(
                parentHandle.Get(),
                absolute.filename().native(),
                FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
            if (relative.m_Handle.IsValid())
            {
                return fail(
                    AtomicFileError::Conflict,
                    "authorized absent leaf already exists",
                    ERROR_FILE_EXISTS);
            }
            if (!relative.m_bAbsent)
            {
                return fail(
                    AtomicFileError::IoFailure,
                    "could not prove authorized leaf absence",
                    relative.m_NativeError);
            }
            impl->m_View.m_CanonicalParentPath = *canonicalParent;
            impl->m_View.m_CanonicalPath =
                (*canonicalParent / absolute.filename()).lexically_normal();
            impl->m_View.m_Volume = parentIdentity->m_Volume;
            impl->m_View.m_Parent = *parentIdentity;
            impl->m_View.m_bSupportedBackend = true;
            impl->m_Handle = std::move(parentHandle);
        }

        if (!request.m_Authorize(request.m_Context, impl->m_View))
        {
            return fail(
                AtomicFileError::Conflict,
                "caller rejected the Core-opened path authorization view");
        }
        return Ant::Success<AuthorizedAtomicPath, AtomicFileResult>(
            AuthorizedAtomicPath(std::move(impl)));
#endif
    }

    AtomicRecordInspectionResult AtomicFileWriter::InspectRecordManifestReadOnly(
        AuthorizedAtomicPath&& authorizedRecord)
    {
        auto fail = [](AtomicFileError error,
                       std::string reason,
                       std::uint32_t nativeError = 0) -> AtomicRecordInspectionResult {
            return Ant::Failure<InspectedAtomicRecordManifest, AtomicFileResult>(MakeResult(
                AtomicFileOutcome::NotCommitted,
                error,
                AtomicFilePhase::Reconcile,
                std::move(reason),
                {},
                nativeError));
        };
        if (authorizedRecord.m_Impl == nullptr ||
            authorizedRecord.m_Impl->m_View.m_Role != AtomicPathRole::Record ||
            authorizedRecord.m_Impl->m_View.m_ExpectedState !=
                AtomicPathExpectedState::ExistingRegularFile ||
            authorizedRecord.m_Impl->m_View.m_Purpose !=
                AtomicPathPurpose::RecordInspectionAndReconcile)
        {
            return fail(
                AtomicFileError::Conflict,
                "record inspection requires one authorized existing record capability");
        }
#if !defined(_WIN32)
        return fail(
            AtomicFileError::UnsupportedAtomicReplace,
            "record inspection backend is unavailable");
#else
        LARGE_INTEGER size{};
        if (::GetFileSizeEx(authorizedRecord.m_Impl->m_Handle.Get(), &size) == 0 ||
            size.QuadPart < 0)
        {
            return fail(
                AtomicFileError::IoFailure,
                "could not inspect authorized record byte count",
                ::GetLastError());
        }
        if (static_cast<std::uint64_t>(size.QuadPart) > MaximumRecordBytes)
        {
            return fail(
                AtomicFileError::RecordLimitsExceeded,
                "authorized record exceeds the 512 KiB limit",
                ERROR_FILE_TOO_LARGE);
        }
        SnapshotResult record = CaptureSnapshotFromHandle(
            authorizedRecord.m_Impl->m_Handle.Get(),
            MaximumRecordBytes);
        if (!record.m_bSuccess ||
            record.m_Evidence.m_File != authorizedRecord.m_Impl->m_View.m_File ||
            record.m_Evidence.m_CanonicalPath !=
                authorizedRecord.m_Impl->m_View.m_CanonicalPath)
        {
            return fail(
                AtomicFileError::IoFailure,
                record.m_Failure.m_Reason.empty()
                    ? "authorized record identity or canonical path changed"
                    : record.m_Failure.m_Reason,
                record.m_Failure.m_Code);
        }
        ParsedRecord parsed;
        const RecordParseFailure parseFailure = ParseRecord(record.m_Content, parsed);
        if (parseFailure != RecordParseFailure::None)
        {
            return fail(
                parseFailure == RecordParseFailure::Limits
                    ? AtomicFileError::RecordLimitsExceeded
                    : AtomicFileError::CorruptRecoveryRecord,
                parseFailure == RecordParseFailure::Limits
                    ? "authorized record exceeds fixed parser limits"
                    : "authorized record schema, checksum, or complete frame prefix is corrupt");
        }
        std::string inspectedRecordPathUtf8 =
            PathToUtf8(authorizedRecord.m_Impl->m_View.m_CanonicalPath);
        if (inspectedRecordPathUtf8.empty() ||
            inspectedRecordPathUtf8.size() > AtomicRecordMaxPathUtf8Bytes)
        {
            return fail(
                inspectedRecordPathUtf8.size() > AtomicRecordMaxPathUtf8Bytes
                    ? AtomicFileError::RecordLimitsExceeded
                    : AtomicFileError::IoFailure,
                inspectedRecordPathUtf8.size() > AtomicRecordMaxPathUtf8Bytes
                    ? "authorized record canonical path exceeds the 64 KiB projection limit"
                    : "authorized record canonical path could not be encoded as strict UTF-8");
        }

        Ant::UniquePtr<InspectedAtomicRecordManifest::Impl> impl =
            Ant::MakeUnique<InspectedAtomicRecordManifest::Impl>();
        impl->m_OperationId = parsed.m_Evidence.m_OperationId;
        impl->m_Operation = parsed.m_Operation;
        impl->m_Evidence = std::move(parsed.m_Evidence);
        impl->m_RecordSnapshot = record.m_Evidence;
        impl->m_TestFault = authorizedRecord.m_Impl->m_TestFault;
        impl->m_Record = std::move(authorizedRecord);
        impl->m_bHasCompleteOutcome = parsed.m_bHasCompleteOutcome;
        impl->m_LastOutcome = parsed.m_LastOutcome;
        impl->m_LastError = parsed.m_LastError;
        impl->m_LastPhase = parsed.m_LastPhase;
        impl->m_LastNativeError = parsed.m_LastNativeError;
        impl->m_CompleteFrameCount = parsed.m_CompleteFrameCount;
        impl->m_RolePathUtf8 = std::move(parsed.m_RolePathUtf8);
        impl->m_RolePathUtf8[
            static_cast<std::size_t>(AtomicPathRole::Record)] =
            std::move(inspectedRecordPathUtf8);
        impl->m_StablePrefixBytes.assign(
            reinterpret_cast<const std::uint8_t*>(record.m_Content.data()),
            reinterpret_cast<const std::uint8_t*>(record.m_Content.data()) +
                parsed.m_StablePrefixByteCount);
        if (impl->m_TestFault == AtomicFileTestFault::ProjectionExactBounds)
        {
            try
            {
                // The exact-bound seam materializes source-owned maximum
                // participant paths, stable bytes, and frame count. The
                // Record role remains bound to the inspected handle path.
                constexpr std::array<char, AtomicRecordMaxRoles> Fill = {
                    '\0', 't', 'c', 'b'};
                for (std::size_t index =
                         static_cast<std::size_t>(AtomicPathRole::Target);
                     index < impl->m_RolePathUtf8.size();
                     ++index)
                {
                    impl->m_RolePathUtf8[index].assign(
                        AtomicRecordMaxPathUtf8Bytes,
                        Fill[index]);
                }
                impl->m_StablePrefixBytes.resize(
                    AtomicRecordMaxProjectionStableBytes,
                    std::uint8_t{0xa5});
                impl->m_CompleteFrameCount = AtomicRecordMaxCompleteFrames;
            }
            catch (const std::bad_alloc&)
            {
                return fail(
                    AtomicFileError::ResourceExhausted,
                    "could not materialize exact-bound manifest backing storage");
            }
        }
        return Ant::Success<InspectedAtomicRecordManifest, AtomicFileResult>(
            InspectedAtomicRecordManifest(std::move(impl)));
#endif
    }

    ExactObjectRemovalPrepareResult AtomicFileWriter::PrepareExactObjectRemoval(
        AuthorizedAtomicPath&& authorizedObject,
        Ant::Guid operationId,
        FileIdentity expectedIdentity,
        ContentFingerprint expectedContent)
    {
        auto fail = [](AtomicFileError error,
                       std::string reason,
                       const AtomicFileEvidence& evidence = {}) ->
            ExactObjectRemovalPrepareResult {
            return Ant::Failure<ExactObjectRemovalCapability, AtomicFileResult>(MakeResult(
                AtomicFileOutcome::NotCommitted,
                error,
                AtomicFilePhase::Cleanup,
                std::move(reason),
                evidence));
        };
        if (authorizedObject.m_Impl == nullptr || operationId.IsZero() ||
            authorizedObject.m_Impl->m_View.m_ExpectedState !=
                AtomicPathExpectedState::ExistingRegularFile ||
            authorizedObject.m_Impl->m_View.m_Purpose !=
                AtomicPathPurpose::ExactObjectRemoval ||
            !expectedIdentity.IsValid() || !expectedContent.IsValid())
        {
            return fail(
                AtomicFileError::Conflict,
                "exact-object removal requires authorized non-zero identity and fingerprint");
        }
        Ant::UniquePtr<AuthorizedAtomicPath::Impl> authorization =
            std::move(authorizedObject.m_Impl);
#if !defined(_WIN32)
        return fail(
            AtomicFileError::UnsupportedAtomicReplace,
            "exact-object removal backend is unavailable");
#else
        AtomicFileEvidence evidence;
        evidence.m_OperationId = operationId;
        evidence.m_TargetPath = authorization->m_View.m_CanonicalPath;
        SnapshotResult snapshot = CaptureSnapshotFromHandle(
            authorization->m_Handle.Get());
        if (!snapshot.m_bSuccess || snapshot.m_Evidence.m_File != expectedIdentity ||
            snapshot.m_Evidence.m_Content != expectedContent ||
            snapshot.m_Evidence.m_CanonicalPath !=
                authorization->m_View.m_CanonicalPath)
        {
            return fail(
                AtomicFileError::Conflict,
                "authorized exact object does not match journal identity and SHA-256",
                evidence);
        }
        evidence.m_ObservedTarget = snapshot.m_Evidence;
        Ant::UniquePtr<ExactObjectRemovalCapability::Impl> impl =
            Ant::MakeUnique<ExactObjectRemovalCapability::Impl>();
        impl->m_Result = MakeResult(
            AtomicFileOutcome::NotCommitted,
            AtomicFileError::IoFailure,
            AtomicFilePhase::Cleanup,
            "exact-object removal did not complete",
            evidence);
        impl->m_Handle = std::move(authorization->m_Handle);
        impl->m_ExpectedIdentity = expectedIdentity;
        impl->m_ExpectedContent = expectedContent;
        impl->m_ExpectedPath = snapshot.m_Evidence.m_CanonicalPath;
        impl->m_ReadBuffer.resize(
            static_cast<std::size_t>(expectedContent.m_ByteCount));
        impl->m_FinalPathBuffer.resize(
            impl->m_ExpectedPath.native().size() + CanonicalPathBufferSlack);
        impl->m_TestFault = authorization->m_TestFault;
        return Ant::Success<ExactObjectRemovalCapability, AtomicFileResult>(
            ExactObjectRemovalCapability(std::move(impl)));
#endif
    }

    AtomicReconcileAuthorizationResult AtomicFileWriter::BindAuthorizedReconcile(
        InspectedAtomicRecordManifest&& manifest,
        std::vector<AuthorizedAtomicPath>&& completeAuthorizedRoles)
    {
        auto fail = [&](std::string reason) -> AtomicReconcileAuthorizationResult {
            const AtomicFileEvidence evidence = manifest.m_Impl != nullptr
                ? manifest.m_Impl->m_Evidence
                : AtomicFileEvidence{};
            return Ant::Failure<AuthorizedAtomicReconcile, AtomicFileResult>(MakeResult(
                AtomicFileOutcome::NotCommitted,
                AtomicFileError::Conflict,
                AtomicFilePhase::Reconcile,
                std::move(reason),
                evidence));
        };
        if (manifest.m_Impl == nullptr || manifest.m_Impl->m_Record.m_Impl == nullptr ||
            completeAuthorizedRoles.size() != 3)
        {
            return fail(
                "reconciliation binding requires one manifest and exactly three participant roles");
        }

        const AtomicPathAuthorizationView& recordView =
            manifest.m_Impl->m_Record.m_Impl->m_View;
        if (recordView.m_CanonicalPath != manifest.m_Impl->m_Evidence.m_RecordPath ||
            recordView.m_File != manifest.m_Impl->m_RecordSnapshot.m_File ||
            recordView.m_Volume != manifest.m_Impl->m_RecordSnapshot.m_Volume)
        {
            return fail("manifest record path or identity does not match its retained handle");
        }

        if (recordView.m_Role != AtomicPathRole::Record ||
            recordView.m_ExpectedState != AtomicPathExpectedState::ExistingRegularFile ||
            recordView.m_Purpose !=
                AtomicPathPurpose::RecordInspectionAndReconcile)
        {
            return fail("manifest record capability has an invalid role, state, or purpose");
        }

        const auto pathsAlias = [](const std::filesystem::path& left,
                                   const std::filesystem::path& right) noexcept {
#if defined(_WIN32)
            return ::_wcsicmp(left.c_str(), right.c_str()) == 0;
#else
            return left == right;
#endif
        };
        std::array<bool, 4> seenRoles{};
        std::vector<std::filesystem::path> authorizedNamespacePaths;
        authorizedNamespacePaths.reserve(4);
        authorizedNamespacePaths.push_back(recordView.m_CanonicalPath);
        for (AuthorizedAtomicPath& token : completeAuthorizedRoles)
        {
            if (token.m_Impl == nullptr ||
                token.m_Impl->m_View.m_Purpose !=
                    AtomicPathPurpose::ReconcileParticipant ||
                !IsValidAtomicPathRole(token.m_Impl->m_View.m_Role) ||
                !IsValidAtomicPathExpectedState(
                    token.m_Impl->m_View.m_ExpectedState) ||
                token.m_Impl->m_View.m_Role == AtomicPathRole::Record)
            {
                return fail("reconciliation role is missing, invalid, or has the wrong purpose");
            }
            const std::size_t roleIndex =
                static_cast<std::size_t>(token.m_Impl->m_View.m_Role);
            if (roleIndex >= seenRoles.size() || seenRoles[roleIndex])
            {
                return fail("reconciliation contains a duplicate or unknown role");
            }
            seenRoles[roleIndex] = true;
            const std::filesystem::path* expectedPath = nullptr;
            switch (token.m_Impl->m_View.m_Role)
            {
            case AtomicPathRole::Target:
                expectedPath = &manifest.m_Impl->m_Evidence.m_TargetPath;
                break;
            case AtomicPathRole::Candidate:
                expectedPath = &manifest.m_Impl->m_Evidence.m_CandidatePath;
                break;
            case AtomicPathRole::Backup:
                expectedPath = &manifest.m_Impl->m_Evidence.m_BackupPath;
                break;
            case AtomicPathRole::Record:
                break;
            }
            if (expectedPath == nullptr ||
                token.m_Impl->m_View.m_CanonicalPath != *expectedPath ||
                !token.m_Impl->m_View.m_bSupportedBackend ||
                token.m_Impl->m_View.m_Volume != recordView.m_Volume)
            {
                return fail("authorized role path, backend, or volume does not match manifest");
            }
            if (std::ranges::any_of(
                    authorizedNamespacePaths,
                    [&](const std::filesystem::path& authorizedPath) {
                        return pathsAlias(
                            authorizedPath,
                            token.m_Impl->m_View.m_CanonicalPath);
                    }))
            {
                return fail("authorized reconciliation roles alias one namespace path");
            }
            authorizedNamespacePaths.push_back(
                token.m_Impl->m_View.m_CanonicalPath);
        }
        if (!seenRoles[static_cast<std::size_t>(AtomicPathRole::Target)] ||
            !seenRoles[static_cast<std::size_t>(AtomicPathRole::Candidate)] ||
            !seenRoles[static_cast<std::size_t>(AtomicPathRole::Backup)])
        {
            return fail("reconciliation role set is incomplete");
        }

#if defined(_WIN32)
        struct ExistingRoleIdentity final
        {
            AtomicPathRole m_Role = AtomicPathRole::Record;
            FileIdentity m_Identity;
        };
        std::vector<ExistingRoleIdentity> existingIdentities;
        existingIdentities.reserve(4);
        existingIdentities.push_back(ExistingRoleIdentity{
            .m_Role = AtomicPathRole::Record,
            .m_Identity = recordView.m_File,
        });
        for (AuthorizedAtomicPath& token : completeAuthorizedRoles)
        {
            if (token.m_Impl->m_View.m_ExpectedState ==
                AtomicPathExpectedState::ExistingRegularFile)
            {
                const std::optional<std::filesystem::path> currentPath =
                    QueryCanonicalPath(token.m_Impl->m_Handle.Get());
                const std::optional<FileIdentity> currentIdentity =
                    QueryFileIdentity(token.m_Impl->m_Handle.Get());
                const HandleFacts facts = QueryHandleFacts(token.m_Impl->m_Handle.Get());
                if (!currentPath.has_value() || !currentIdentity.has_value() ||
                    *currentPath != token.m_Impl->m_View.m_CanonicalPath ||
                    *currentIdentity != token.m_Impl->m_View.m_File ||
                    !facts.m_bSuccess || !facts.m_bRegularFile || facts.m_bReparsePoint)
                {
                    return fail("authorized existing role changed before capability binding");
                }
                const auto aliased = std::ranges::find_if(
                    existingIdentities,
                    [&](const ExistingRoleIdentity& existing) {
                        return existing.m_Identity == *currentIdentity;
                    });
                if (aliased != existingIdentities.end())
                {
                    const bool bIntentionalBaselineHardLink =
                        manifest.m_Impl->m_Evidence.m_Baseline.m_bPresent &&
                        *currentIdentity ==
                            manifest.m_Impl->m_Evidence.m_Baseline.m_File &&
                        ((aliased->m_Role == AtomicPathRole::Target &&
                          token.m_Impl->m_View.m_Role == AtomicPathRole::Backup) ||
                         (aliased->m_Role == AtomicPathRole::Backup &&
                          token.m_Impl->m_View.m_Role == AtomicPathRole::Target));
                    if (!bIntentionalBaselineHardLink)
                    {
                        return fail(
                            "authorized reconciliation roles alias one file identity");
                    }
                }
                existingIdentities.push_back(ExistingRoleIdentity{
                    .m_Role = token.m_Impl->m_View.m_Role,
                    .m_Identity = *currentIdentity,
                });
            }
            else
            {
                const std::optional<std::filesystem::path> currentParent =
                    QueryCanonicalPath(token.m_Impl->m_Handle.Get());
                const std::optional<FileIdentity> currentParentIdentity =
                    QueryFileIdentity(token.m_Impl->m_Handle.Get());
                if (!currentParent.has_value() || !currentParentIdentity.has_value() ||
                    *currentParent != token.m_Impl->m_View.m_CanonicalParentPath ||
                    *currentParentIdentity != token.m_Impl->m_View.m_Parent)
                {
                    return fail("authorized absent-leaf parent changed before binding");
                }
                RelativeOpenResult current = OpenRelativeExisting(
                    token.m_Impl->m_Handle.Get(),
                    std::filesystem::path(
                        token.m_Impl->m_View.m_CanonicalPath).filename().native(),
                    FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
                if (current.m_Handle.IsValid() || !current.m_bAbsent)
                {
                    return fail("authorized absent leaf changed before capability binding");
                }
            }
        }
#endif

        Ant::UniquePtr<AuthorizedAtomicReconcile::Impl> impl =
            Ant::MakeUnique<AuthorizedAtomicReconcile::Impl>();
        AtomicFileEvidence preMutationEvidence = manifest.m_Impl->m_Evidence;
        preMutationEvidence.m_Warnings.emplace_back(
            "reconciliation processing failed before namespace recovery; durable evidence was preserved");
        impl->m_PreMutationFailure = MakeResult(
            AtomicFileOutcome::Indeterminate,
            AtomicFileError::ResourceExhausted,
            AtomicFilePhase::Reconcile,
            "reconciliation processing could not continue; durable evidence was preserved",
            preMutationEvidence);

        AtomicFileEvidence postRestoreEvidence = manifest.m_Impl->m_Evidence;
        postRestoreEvidence.m_ObservedTarget =
            manifest.m_Impl->m_Evidence.m_Baseline;
        postRestoreEvidence.m_ObservedTarget.m_CanonicalPath =
            manifest.m_Impl->m_Evidence.m_TargetPath;
        postRestoreEvidence.m_Warnings.emplace_back(
            "baseline restore namespace mutation completed but post-restore processing failed; restart reconciliation is required");
        impl->m_PostRestoreFailure = MakeResult(
            AtomicFileOutcome::Indeterminate,
            AtomicFileError::ResourceExhausted,
            AtomicFilePhase::Reconcile,
            "baseline restore completed but post-restore processing did not; durable recovery intent was preserved",
            postRestoreEvidence);

        AtomicFileEvidence postProofEvidence = manifest.m_Impl->m_Evidence;
        postProofEvidence.m_Warnings.emplace_back(
            "reconciliation outcome was proven but post-proof processing failed; the authoritative outcome was retained");
        impl->m_PostProofFailure = MakeResult(
            AtomicFileOutcome::Indeterminate,
            AtomicFileError::ResourceExhausted,
            AtomicFilePhase::Reconcile,
            "reconciliation outcome was proven; post-proof processing did not complete",
            postProofEvidence);
        impl->m_Manifest = std::move(manifest);
        impl->m_Roles = std::move(completeAuthorizedRoles);
        return Ant::Success<AuthorizedAtomicReconcile, AtomicFileResult>(
            AuthorizedAtomicReconcile(std::move(impl)));
    }

    AtomicFileResult AtomicFileWriter::ReconcileAuthorized(
        AuthorizedAtomicReconcile&& authorized) noexcept
    {
        if (authorized.m_Impl == nullptr ||
            authorized.m_Impl->m_Manifest.m_Impl == nullptr)
        {
            AtomicFileResult emptyResult;
            emptyResult.m_Outcome = AtomicFileOutcome::NotCommitted;
            emptyResult.m_Error = AtomicFileError::Conflict;
            emptyResult.m_Phase = AtomicFilePhase::Reconcile;
            return emptyResult;
        }
        Ant::UniquePtr<AuthorizedAtomicReconcile::Impl> reconcile =
            std::move(authorized.m_Impl);
        bool bRestoreNamespaceMutationCompleted = false;
        bool bAuthoritativeOutcomeProven = false;
        AtomicFileOutcome authoritativeOutcome = AtomicFileOutcome::Indeterminate;
        AtomicFileError authoritativeError = AtomicFileError::IoFailure;
        AtomicFilePhase authoritativeFailurePhase = AtomicFilePhase::Reconcile;
        auto preserveAfterException =
            [&](AtomicFileError failureError) noexcept -> AtomicFileResult {
            AtomicFileResult result = bAuthoritativeOutcomeProven
                ? std::move(reconcile->m_PostProofFailure)
                : bRestoreNamespaceMutationCompleted
                    ? std::move(reconcile->m_PostRestoreFailure)
                    : std::move(reconcile->m_PreMutationFailure);
            if (bAuthoritativeOutcomeProven)
            {
                result.m_Outcome = authoritativeOutcome;
                result.m_Error = authoritativeError;
                result.m_Phase = authoritativeFailurePhase;
            }
            else
            {
                result.m_Error = failureError;
            }
#if defined(_WIN32)
            result.m_NativeError = failureError == AtomicFileError::ResourceExhausted
                ? ERROR_NOT_ENOUGH_MEMORY
                : ERROR_GEN_FAILURE;
#endif
            reconcile.reset();
            return result;
        };

        try
        {
        InspectedAtomicRecordManifest::Impl& manifest =
            *reconcile->m_Manifest.m_Impl;
        AtomicFileEvidence evidence = manifest.m_Evidence;
#if !defined(_WIN32)
        return MakeResult(
            AtomicFileOutcome::NotCommitted,
            AtomicFileError::UnsupportedAtomicReplace,
            AtomicFilePhase::Reconcile,
            "authorized reconciliation backend is unavailable",
            evidence);
#else
        struct Observation final
        {
            AuthorizedAtomicPath::Impl* m_Token = nullptr;
            NativeFileHandle m_RelativeHandle;
            SnapshotResult m_Snapshot;
            bool m_bPresent = false;
            bool m_bInspectable = true;

            [[nodiscard]] HANDLE GetHandle() const noexcept
            {
                if (m_RelativeHandle.IsValid())
                {
                    return m_RelativeHandle.Get();
                }
                return m_Token != nullptr ? m_Token->m_Handle.Get() : INVALID_HANDLE_VALUE;
            }
        };

        auto findToken = [&](AtomicPathRole role) -> AuthorizedAtomicPath::Impl* {
            for (AuthorizedAtomicPath& token : reconcile->m_Roles)
            {
                if (token.m_Impl != nullptr && token.m_Impl->m_View.m_Role == role)
                {
                    return token.m_Impl.get();
                }
            }
            return nullptr;
        };
        auto observe = [&](AtomicPathRole role) -> Observation {
            Observation observation;
            observation.m_Token = findToken(role);
            if (observation.m_Token == nullptr)
            {
                observation.m_bInspectable = false;
                return observation;
            }
            if (observation.m_Token->m_View.m_ExpectedState ==
                AtomicPathExpectedState::ExistingRegularFile)
            {
                observation.m_bPresent = true;
                observation.m_Snapshot = CaptureSnapshotFromHandle(
                    observation.m_Token->m_Handle.Get());
                observation.m_bInspectable = observation.m_Snapshot.m_bSuccess;
                return observation;
            }
            RelativeOpenResult relative = OpenRelativeExisting(
                observation.m_Token->m_Handle.Get(),
                observation.m_Token->m_View.m_CanonicalPath.filename().native(),
                GENERIC_READ | DELETE,
                FILE_SHARE_READ | FILE_SHARE_DELETE);
            if (relative.m_bAbsent)
            {
                return observation;
            }
            if (!relative.m_Handle.IsValid())
            {
                observation.m_bInspectable = false;
                return observation;
            }
            const HandleFacts facts = QueryHandleFacts(relative.m_Handle.Get());
            if (!facts.m_bSuccess || !facts.m_bRegularFile || facts.m_bReparsePoint)
            {
                observation.m_bInspectable = false;
                return observation;
            }
            observation.m_bPresent = true;
            observation.m_RelativeHandle = std::move(relative.m_Handle);
            observation.m_Snapshot = CaptureSnapshotFromHandle(
                observation.m_RelativeHandle.Get());
            observation.m_bInspectable = observation.m_Snapshot.m_bSuccess;
            return observation;
        };

        Observation target = observe(AtomicPathRole::Target);
        Observation candidate = observe(AtomicPathRole::Candidate);
        Observation backup = observe(AtomicPathRole::Backup);
        if (target.m_bPresent && target.m_Snapshot.m_bSuccess)
        {
            evidence.m_ObservedTarget = target.m_Snapshot.m_Evidence;
        }

        auto matches = [](const Observation& observation,
                          const FileSnapshotEvidence& expected) noexcept {
            return observation.m_bPresent && observation.m_bInspectable &&
                expected.m_bPresent &&
                observation.m_Snapshot.m_Evidence.m_File == expected.m_File &&
                observation.m_Snapshot.m_Evidence.m_Content == expected.m_Content;
        };
        auto markAuthoritativeOutcome =
            [&](AtomicFileOutcome outcome,
                AtomicFileError error,
                FileSnapshotEvidence* observedTarget = nullptr) noexcept {
            bAuthoritativeOutcomeProven = true;
            authoritativeOutcome = outcome;
            authoritativeError = error;
            if (observedTarget != nullptr)
            {
                reconcile->m_PostProofFailure.m_Evidence.m_ObservedTarget =
                    std::move(*observedTarget);
            }
        };
        auto deleteExactObservation = [&](Observation& observation,
                                           const FileSnapshotEvidence& expected) noexcept {
            if (!matches(observation, expected))
            {
                return !observation.m_bPresent;
            }
            if (observation.m_Token == nullptr)
            {
                return false;
            }
            NativeFileHandle& exactHandle = observation.m_RelativeHandle.IsValid()
                ? observation.m_RelativeHandle
                : observation.m_Token->m_Handle;
            const ExactDispositionResult removed = DisposeExactOpenHandle(
                exactHandle,
                observation.m_Token->m_View.m_CanonicalPath,
                expected.m_File);
            if (!removed.m_bRemoved)
            {
                return false;
            }
            observation.m_bPresent = false;
            return true;
        };

        auto appendOutcome = [&](AtomicFileOutcome outcome,
                                 AtomicFileError error) -> bool {
            AuthorizedAtomicPath::Impl* record = manifest.m_Record.m_Impl.get();
            if (record == nullptr || !record->m_Handle.IsValid())
            {
                return false;
            }
            SnapshotResult beforeAppend =
                CaptureSnapshotFromHandle(record->m_Handle.Get());
            if (!beforeAppend.m_bSuccess ||
                beforeAppend.m_Evidence.m_File != manifest.m_RecordSnapshot.m_File ||
                beforeAppend.m_Evidence.m_Content != manifest.m_RecordSnapshot.m_Content ||
                beforeAppend.m_Evidence.m_Content.m_ByteCount <
                    manifest.m_StablePrefixBytes.size())
            {
                return false;
            }
            if (beforeAppend.m_Evidence.m_Content.m_ByteCount !=
                manifest.m_StablePrefixBytes.size())
            {
                LARGE_INTEGER stableEnd{};
                stableEnd.QuadPart = static_cast<LONGLONG>(
                    manifest.m_StablePrefixBytes.size());
                if (::SetFilePointerEx(
                        record->m_Handle.Get(),
                        stableEnd,
                        nullptr,
                        FILE_BEGIN) == 0 ||
                    ::SetEndOfFile(record->m_Handle.Get()) == 0 ||
                    ::FlushFileBuffers(record->m_Handle.Get()) == 0)
                {
                    return false;
                }
                SnapshotResult truncated =
                    CaptureSnapshotFromHandle(record->m_Handle.Get());
                if (!truncated.m_bSuccess ||
                    truncated.m_Evidence.m_File != manifest.m_RecordSnapshot.m_File ||
                    truncated.m_Content.size() != manifest.m_StablePrefixBytes.size() ||
                    !std::equal(
                        truncated.m_Content.begin(),
                        truncated.m_Content.end(),
                        reinterpret_cast<const char*>(
                            manifest.m_StablePrefixBytes.data())))
                {
                    return false;
                }
                manifest.m_RecordSnapshot = truncated.m_Evidence;
            }
            const std::string frame = SerializeOutcomeFrame(
                outcome,
                error,
                AtomicFilePhase::Reconcile,
                0);
            try
            {
                // Reserve owned typed-projection storage before mutating the
                // durable record. The insert after FlushFileBuffers is then
                // non-allocating and keeps a second append from mistaking the
                // just-written frame for a torn tail.
                manifest.m_StablePrefixBytes.reserve(
                    manifest.m_StablePrefixBytes.size() + frame.size());
            }
            catch (const std::bad_alloc&)
            {
                return false;
            }
            LARGE_INTEGER end{};
            if (::SetFilePointerEx(record->m_Handle.Get(), end, nullptr, FILE_END) == 0)
            {
                return false;
            }
            const NativeFailure writeFailure = WriteAll(record->m_Handle.Get(), frame);
            if (!writeFailure.m_Reason.empty() ||
                ::FlushFileBuffers(record->m_Handle.Get()) == 0)
            {
                return false;
            }
            SnapshotResult updated = CaptureSnapshotFromHandle(record->m_Handle.Get());
            if (!updated.m_bSuccess ||
                updated.m_Evidence.m_File != manifest.m_RecordSnapshot.m_File)
            {
                return false;
            }
            manifest.m_RecordSnapshot = updated.m_Evidence;
            manifest.m_StablePrefixBytes.insert(
                manifest.m_StablePrefixBytes.end(),
                reinterpret_cast<const std::uint8_t*>(frame.data()),
                reinterpret_cast<const std::uint8_t*>(frame.data() + frame.size()));
            manifest.m_bHasCompleteOutcome = true;
            manifest.m_LastOutcome = outcome;
            manifest.m_LastError = error;
            manifest.m_LastPhase = AtomicFilePhase::Reconcile;
            manifest.m_LastNativeError = 0;
            ++manifest.m_CompleteFrameCount;
            return true;
        };
        auto deleteRecord = [&]() {
            AuthorizedAtomicPath::Impl* record = manifest.m_Record.m_Impl.get();
            if (record == nullptr || !record->m_Handle.IsValid())
            {
                return false;
            }
            if (manifest.m_TestFault ==
                AtomicFileTestFault::ReconcileRecordCleanupResourceExhausted)
            {
                throw std::bad_alloc{};
            }
            SnapshotResult current = CaptureSnapshotFromHandle(record->m_Handle.Get());
            if (!current.m_bSuccess ||
                current.m_Evidence.m_File != manifest.m_RecordSnapshot.m_File ||
                current.m_Evidence.m_Content != manifest.m_RecordSnapshot.m_Content)
            {
                return false;
            }
            return DisposeExactOpenHandle(
                       record->m_Handle,
                       record->m_View.m_CanonicalPath,
                       current.m_Evidence.m_File)
                .m_bRemoved;
        };

        AtomicFileOutcome resolvedOutcome = AtomicFileOutcome::Indeterminate;
        AtomicFileError resolvedError = AtomicFileError::IoFailure;
        std::string reason = "authorized durable state could not be resolved";
        bool bCanCleanupCandidate = false;
        bool bCanCleanupBackup = false;
        bool bRestoreBaseline = false;
        bool bPreserveAllEvidence = false;

        if (matches(target, manifest.m_Evidence.m_Candidate))
        {
            resolvedOutcome = AtomicFileOutcome::Committed;
            resolvedError = AtomicFileError::None;
            reason.clear();
            bCanCleanupCandidate = true;
            bCanCleanupBackup = manifest.m_Evidence.m_Baseline.m_bPresent;
        }
        else if (manifest.m_Evidence.m_Baseline.m_bPresent &&
                 matches(target, manifest.m_Evidence.m_Baseline))
        {
            resolvedOutcome = AtomicFileOutcome::NotCommitted;
            resolvedError = AtomicFileError::None;
            reason = "baseline remains authoritative";
            bCanCleanupCandidate = true;
            bCanCleanupBackup = true;
        }
        else if (manifest.m_Operation == AtomicFileOperation::ReplaceExisting &&
                 !target.m_bPresent && target.m_bInspectable &&
                 matches(backup, manifest.m_Evidence.m_Baseline) &&
                 matches(candidate, manifest.m_Evidence.m_Candidate))
        {
            resolvedOutcome = AtomicFileOutcome::NotCommitted;
            resolvedError = AtomicFileError::None;
            reason = "restored the exact baseline after interrupted replacement";
            bRestoreBaseline = true;
            bCanCleanupCandidate = true;
        }
        else if (manifest.m_Operation == AtomicFileOperation::InstallIfAbsent)
        {
            if (target.m_bPresent && target.m_bInspectable)
            {
                resolvedOutcome = AtomicFileOutcome::NotCommitted;
                resolvedError = AtomicFileError::Conflict;
                reason = "foreign install-if-absent target remains authoritative";
                bCanCleanupCandidate = true;
            }
            else if (!target.m_bPresent && target.m_bInspectable &&
                     matches(candidate, manifest.m_Evidence.m_Candidate))
            {
                resolvedOutcome = AtomicFileOutcome::NotCommitted;
                resolvedError = AtomicFileError::None;
                reason = "install candidate was proven not published";
                bCanCleanupCandidate = true;
            }
            else if (!target.m_bPresent && target.m_bInspectable &&
                     !candidate.m_bPresent && candidate.m_bInspectable &&
                     manifest.m_bHasCompleteOutcome &&
                     manifest.m_LastOutcome == AtomicFileOutcome::NotCommitted)
            {
                resolvedOutcome = AtomicFileOutcome::NotCommitted;
                resolvedError = manifest.m_LastError;
                reason = "durable outcome proves the absent install was not committed";
            }
        }
        if (manifest.m_bHasCompleteOutcome &&
            manifest.m_LastOutcome != AtomicFileOutcome::Indeterminate &&
            (resolvedOutcome == AtomicFileOutcome::Indeterminate ||
             resolvedOutcome != manifest.m_LastOutcome ||
             resolvedError != manifest.m_LastError))
        {
            resolvedOutcome = manifest.m_LastOutcome;
            resolvedError = manifest.m_LastError;
            reason = "complete durable outcome is authoritative; provisional evidence is retained";
            bCanCleanupCandidate = false;
            bCanCleanupBackup = false;
            bRestoreBaseline = false;
            bPreserveAllEvidence = true;
            markAuthoritativeOutcome(
                resolvedOutcome,
                resolvedError,
                target.m_bPresent && target.m_bInspectable
                    ? &target.m_Snapshot.m_Evidence
                    : nullptr);
            evidence.m_Warnings.emplace_back(
                "participant state did not permit safe matching-only cleanup");
        }

        if (resolvedOutcome != AtomicFileOutcome::Indeterminate &&
            !bRestoreBaseline && !bAuthoritativeOutcomeProven)
        {
            markAuthoritativeOutcome(
                resolvedOutcome,
                resolvedError,
                target.m_bPresent && target.m_bInspectable
                    ? &target.m_Snapshot.m_Evidence
                    : nullptr);
        }

        if (resolvedOutcome == AtomicFileOutcome::Indeterminate)
        {
            evidence.m_Warnings.emplace_back(
                "authorized reconciliation preserved every remaining participant");
            return MakeResult(
                resolvedOutcome,
                resolvedError,
                AtomicFilePhase::Reconcile,
                std::move(reason),
                evidence);
        }

        if (bRestoreBaseline)
        {
            const bool bRecoveryIntentAlreadyDurable =
                manifest.m_bHasCompleteOutcome &&
                manifest.m_LastOutcome == AtomicFileOutcome::Indeterminate &&
                manifest.m_LastError == AtomicFileError::None &&
                manifest.m_LastPhase == AtomicFilePhase::Reconcile;
            const std::uint32_t requiredFrames =
                bRecoveryIntentAlreadyDurable ? 1u : 2u;
            if (manifest.m_CompleteFrameCount > AtomicRecordMaxCompleteFrames ||
                AtomicRecordMaxCompleteFrames - manifest.m_CompleteFrameCount <
                    requiredFrames)
            {
                evidence.m_Warnings.emplace_back(
                    "baseline restore requires durable intent and outcome frame capacity");
                return MakeResult(
                    AtomicFileOutcome::Indeterminate,
                    AtomicFileError::RecordLimitsExceeded,
                    AtomicFilePhase::Reconcile,
                    "baseline restore did not mutate the namespace because the durable record has no recovery-frame capacity",
                    evidence);
            }
            if (!bRecoveryIntentAlreadyDurable &&
                !appendOutcome(
                    AtomicFileOutcome::Indeterminate,
                    AtomicFileError::None))
            {
                evidence.m_Warnings.emplace_back(
                    "could not append and flush baseline recovery intent");
                return MakeResult(
                    AtomicFileOutcome::Indeterminate,
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::Reconcile,
                    "baseline restore did not mutate the namespace because recovery intent was not durable",
                    evidence);
            }
            if (manifest.m_TestFault ==
                AtomicFileTestFault::ReconcileAfterRecoveryIntent)
            {
                evidence.m_Warnings.emplace_back(
                    "injected interruption after durable baseline recovery intent");
                return MakeResult(
                    AtomicFileOutcome::Indeterminate,
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::Reconcile,
                    "baseline recovery intent is durable and namespace restore has not begun",
                    evidence);
            }
            std::vector<std::byte> renameStorage(
                offsetof(NativeFileRenameInformation, m_FileName) +
                manifest.m_Evidence.m_TargetPath.filename().native().size() *
                    sizeof(wchar_t));
            std::uint32_t renameError = ERROR_SUCCESS;
            if (!RenameOpenHandleNoReplace(
                backup.GetHandle(),
                    target.m_Token->m_Handle.Get(),
                    manifest.m_Evidence.m_TargetPath.filename().native(),
                    renameStorage,
                    renameError))
            {
                evidence.m_Warnings.emplace_back(
                    "exact baseline restore failed; evidence was preserved");
                return MakeResult(
                    AtomicFileOutcome::Indeterminate,
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::Reconcile,
                    "baseline restore namespace result could not be proven",
                    evidence,
                    renameError);
            }
            bRestoreNamespaceMutationCompleted = true;
            if (manifest.m_TestFault ==
                AtomicFileTestFault::PostRecoveryRestoreResourceExhausted)
            {
                throw std::bad_alloc{};
            }
            SnapshotResult restored = CaptureSnapshotFromHandle(backup.GetHandle());
            if (!restored.m_bSuccess ||
                restored.m_Evidence.m_File != manifest.m_Evidence.m_Baseline.m_File ||
                restored.m_Evidence.m_Content != manifest.m_Evidence.m_Baseline.m_Content ||
                restored.m_Evidence.m_CanonicalPath != manifest.m_Evidence.m_TargetPath)
            {
                evidence.m_Warnings.emplace_back(
                    "baseline restore could not be revalidated through its retained handle");
                return MakeResult(
                    AtomicFileOutcome::Indeterminate,
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::Reconcile,
                    "baseline restore evidence is unresolved",
                    evidence);
            }
            markAuthoritativeOutcome(
                resolvedOutcome,
                resolvedError,
                &restored.m_Evidence);
            evidence.m_ObservedTarget =
                reconcile->m_PostProofFailure.m_Evidence.m_ObservedTarget;
        }

        const bool bOutcomeAlreadyDurable = manifest.m_bHasCompleteOutcome &&
            manifest.m_LastOutcome == resolvedOutcome &&
            manifest.m_LastError == resolvedError;
        if (!bOutcomeAlreadyDurable &&
            (manifest.m_CompleteFrameCount >= AtomicRecordMaxCompleteFrames ||
             !appendOutcome(resolvedOutcome, resolvedError)))
        {
            evidence.m_Warnings.emplace_back(
                "could not append and flush the reconciled outcome frame; matching evidence was preserved");
            return MakeResult(
                resolvedOutcome,
                resolvedError,
                AtomicFilePhase::Reconcile,
                std::move(reason),
                evidence);
        }
        if (bPreserveAllEvidence)
        {
            return MakeResult(
                resolvedOutcome,
                resolvedError,
                AtomicFilePhase::Reconcile,
                std::move(reason),
                evidence);
        }

        authoritativeFailurePhase = AtomicFilePhase::Cleanup;
        bool bCleanupComplete = true;
        if (bCanCleanupCandidate && candidate.m_bPresent &&
            !deleteExactObservation(candidate, manifest.m_Evidence.m_Candidate))
        {
            bCleanupComplete = false;
            evidence.m_Warnings.emplace_back(
                "candidate cleanup identity or SHA-256 did not match");
        }
        if (bCanCleanupBackup && backup.m_bPresent &&
            !deleteExactObservation(backup, manifest.m_Evidence.m_Baseline))
        {
            bCleanupComplete = false;
            evidence.m_Warnings.emplace_back(
                "backup cleanup identity or SHA-256 did not match");
        }
        if (bCleanupComplete && !deleteRecord())
        {
            evidence.m_Warnings.emplace_back(
                "durable record cleanup identity or SHA-256 did not match");
        }
        if (manifest.m_TestFault ==
            AtomicFileTestFault::ReconcileFinalResultResourceExhausted)
        {
            throw std::bad_alloc{};
        }
        return MakeResult(
            resolvedOutcome,
            resolvedError,
            AtomicFilePhase::Cleanup,
            std::move(reason),
            evidence);
#endif
        }
        catch (const std::bad_alloc&)
        {
            return preserveAfterException(AtomicFileError::ResourceExhausted);
        }
        catch (...)
        {
            return preserveAfterException(AtomicFileError::IoFailure);
        }
    }

    AtomicFilePrepareResult AtomicFileWriter::Prepare(const AtomicFileRequest& request)
    {
        Ant::UniquePtr<PreparedAtomicFile::Impl> impl =
            Ant::MakeUnique<PreparedAtomicFile::Impl>();
        impl->m_Operation = request.m_Operation;
        if (request.m_TestHooks != nullptr)
        {
            impl->m_TestHooks = *request.m_TestHooks;
        }
        impl->m_Evidence.m_OperationId = impl->m_TestHooks.m_OperationId.IsZero()
            ? Ant::Guid::NewGuid()
            : impl->m_TestHooks.m_OperationId;

        auto fail = [&](AtomicFileError error,
                         AtomicFilePhase phase,
                         std::string reason,
                         std::uint32_t nativeError = 0) -> AtomicFilePrepareResult {
#if defined(_WIN32)
            const bool bOwnedCandidate = impl->m_bOwnsCandidate;
            const bool bOwnedBackup = impl->m_bOwnsBackup;
            const bool bOwnedRecord = impl->m_bOwnsRecord;
            impl->CleanupOwnedEvidence();
            if (bOwnedCandidate && impl->m_bOwnsCandidate)
            {
                impl->m_Evidence.m_Warnings.emplace_back(
                    "prepared candidate cleanup identity, hash, path, or native disposition did not match; durable evidence was preserved");
            }
            if (bOwnedBackup && impl->m_bOwnsBackup)
            {
                impl->m_Evidence.m_Warnings.emplace_back(
                    "prepared backup cleanup identity, hash, path, or native disposition did not match; durable evidence was preserved");
            }
            if (bOwnedRecord && impl->m_bOwnsRecord)
            {
                impl->m_Evidence.m_Warnings.emplace_back(
                    "prepared durable record cleanup identity or hash did not match");
            }
#endif
            AtomicFileResult result = MakeResult(
                AtomicFileOutcome::NotCommitted,
                error,
                phase,
                std::move(reason),
                impl->m_Evidence,
                nativeError);
            impl.reset();
            return Ant::Failure<PreparedAtomicFile, AtomicFileResult>(std::move(result));
        };

        if (!IsValidAtomicFileOperation(request.m_Operation))
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ProbeBackend,
                "atomic-file request contains an invalid operation");
        }

        auto checkpoint = [&](AtomicFilePhase phase) noexcept {
            if (impl->m_TestHooks.m_Checkpoint != nullptr)
            {
                impl->m_TestHooks.m_Checkpoint(
                    impl->m_TestHooks.m_CheckpointContext,
                    phase);
            }
        };

        if (request.m_TargetPath.empty() || request.m_TargetPath.filename().empty() ||
            request.m_TargetPath.filename() == "." || request.m_TargetPath.filename() == "..")
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ProbeBackend,
                "atomic-file target must contain one valid leaf name");
        }

#if !defined(_WIN32)
        return fail(
            AtomicFileError::UnsupportedAtomicReplace,
            AtomicFilePhase::ProbeBackend,
            "no proven atomic replacement backend is available on this platform");
#else
        checkpoint(AtomicFilePhase::ProbeBackend);
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::UnsupportedBackend ||
            impl->m_TestHooks.m_Fault == AtomicFileTestFault::UnprovableCanonicalIdentity ||
            impl->m_TestHooks.m_Fault == AtomicFileTestFault::CrossVolume)
        {
            const char* reason = "injected unsupported atomic replacement backend";
            if (impl->m_TestHooks.m_Fault ==
                AtomicFileTestFault::UnprovableCanonicalIdentity)
            {
                reason = "injected unprovable canonical identity";
            }
            else if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::CrossVolume)
            {
                reason = "injected cross-volume atomic replacement request";
            }
            return fail(
                AtomicFileError::UnsupportedAtomicReplace,
                AtomicFilePhase::ProbeBackend,
                reason);
        }
        std::error_code absoluteError;
        const std::filesystem::path absoluteTarget =
            std::filesystem::absolute(request.m_TargetPath, absoluteError);
        if (absoluteError)
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ProbeBackend,
                "could not make atomic-file target absolute: " + absoluteError.message());
        }

        BackendProbe targetProbe = ProbeDirectory(absoluteTarget.parent_path());
        if (!targetProbe.m_bSupported)
        {
            return fail(
                AtomicFileError::UnsupportedAtomicReplace,
                AtomicFilePhase::ProbeBackend,
                targetProbe.m_Failure.m_Reason,
                targetProbe.m_Failure.m_Code);
        }

        const std::filesystem::path requestedRecordDirectory =
            request.m_RecordDirectory.empty()
            ? absoluteTarget.parent_path()
            : std::filesystem::absolute(request.m_RecordDirectory, absoluteError);
        if (absoluteError)
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ProbeBackend,
                "could not make atomic-file record directory absolute: " +
                    absoluteError.message());
        }
        BackendProbe recordProbe = ProbeDirectory(requestedRecordDirectory);
        if (!recordProbe.m_bSupported || recordProbe.m_Volume != targetProbe.m_Volume)
        {
            return fail(
                AtomicFileError::UnsupportedAtomicReplace,
                AtomicFilePhase::ProbeBackend,
                recordProbe.m_bSupported
                    ? "atomic-file target and durable record must be on the same volume"
                    : recordProbe.m_Failure.m_Reason,
                recordProbe.m_Failure.m_Code);
        }

        impl->m_Evidence.m_BackendName = "WindowsLocalFixedNTFS";
        impl->m_Evidence.m_TargetPath =
            (targetProbe.m_CanonicalDirectory / absoluteTarget.filename()).lexically_normal();
        const std::filesystem::path canonicalRecordDirectory =
            recordProbe.m_CanonicalDirectory;

        if (request.m_Operation == AtomicFileOperation::InstallIfAbsent)
        {
            checkpoint(AtomicFilePhase::OpenBaseline);
            const DWORD attributes =
                ::GetFileAttributesW(impl->m_Evidence.m_TargetPath.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES)
            {
                return fail(
                    AtomicFileError::Conflict,
                    AtomicFilePhase::OpenBaseline,
                    "install-if-absent target already exists");
            }
            const DWORD absenceError = ::GetLastError();
            if (absenceError != ERROR_FILE_NOT_FOUND && absenceError != ERROR_PATH_NOT_FOUND)
            {
                const NativeFailure failure =
                    MakeNativeFailure("could not prove target absence", absenceError);
                return fail(
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::OpenBaseline,
                    failure.m_Reason,
                    failure.m_Code);
            }
            impl->m_Evidence.m_Baseline.m_CanonicalPath = impl->m_Evidence.m_TargetPath;
            impl->m_Evidence.m_Baseline.m_Volume = targetProbe.m_Volume;
            impl->m_InstallTargetParentHandle = NativeFileHandle(::CreateFileW(
                targetProbe.m_CanonicalDirectory.c_str(),
                FILE_READ_ATTRIBUTES | FILE_TRAVERSE,
                FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                nullptr));
            if (!impl->m_InstallTargetParentHandle.IsValid())
            {
                const NativeFailure failure = MakeNativeFailure(
                    "could not retain install target parent",
                    ::GetLastError());
                return fail(
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::OpenBaseline,
                    failure.m_Reason,
                    failure.m_Code);
            }
        }
        else
        {
            checkpoint(AtomicFilePhase::OpenBaseline);
            SnapshotResult baseline = CaptureSnapshot(
                impl->m_Evidence.m_TargetPath,
                true,
                true);
            if (!baseline.m_bSuccess)
            {
                return fail(
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::OpenBaseline,
                    baseline.m_Failure.m_Reason,
                    baseline.m_Failure.m_Code);
            }
            if (baseline.m_Evidence.m_Volume != targetProbe.m_Volume)
            {
                return fail(
                    AtomicFileError::UnsupportedAtomicReplace,
                    AtomicFilePhase::OpenBaseline,
                    "target identity is not on the probed replacement volume");
            }
            impl->m_Evidence.m_TargetPath = baseline.m_Evidence.m_CanonicalPath;
            impl->m_Evidence.m_Baseline = baseline.m_Evidence;
            impl->m_BaselineHandle = std::move(baseline.m_Handle);
        }

        const std::wstring operationText =
            std::filesystem::path(impl->m_Evidence.m_OperationId.ToString()).native();
        // The durable record stores the exact target identity. Its private files
        // need a unique sibling name, even when appending a GUID to the user's
        // leaf would exceed an NTFS component or Win32 path limit.
        auto siblingStem = absoluteTarget.filename().native();
        const std::size_t maxSuffix = std::wstring_view(L".ant-replace.").size() + operationText.size() + std::wstring_view(L".record").size();
        const auto parentLength = std::max(targetProbe.m_CanonicalDirectory.native().size(), canonicalRecordDirectory.native().size());
        if (siblingStem.size() + maxSuffix > 255 || parentLength + 1 + siblingStem.size() + maxSuffix >= MAX_PATH)
            siblingStem.clear();
        std::uint32_t candidateCreateError = ERROR_SUCCESS;
        std::optional<NativeFileHandle> candidateHandle;
        checkpoint(AtomicFilePhase::CreateCandidate);
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::CreateCandidate)
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::CreateCandidate,
                "injected candidate creation failure");
        }
        for (std::size_t attempt = 0; attempt < 128; ++attempt)
        {
            std::wstring suffix = L".ant-candidate." + operationText;
            if (attempt != 0)
            {
                suffix += L"." + std::to_wstring(attempt);
            }
            impl->m_Evidence.m_CandidatePath =
                targetProbe.m_CanonicalDirectory /
                (siblingStem + suffix);
            candidateHandle = CreateExclusiveFile(
                impl->m_Evidence.m_CandidatePath,
                FILE_ATTRIBUTE_TEMPORARY,
                candidateCreateError);
            if (candidateHandle.has_value())
            {
                break;
            }
            if (candidateCreateError != ERROR_FILE_EXISTS &&
                candidateCreateError != ERROR_ALREADY_EXISTS)
            {
                const NativeFailure failure = MakeNativeFailure(
                    "could not create atomic-file candidate",
                    candidateCreateError);
                return fail(
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::CreateCandidate,
                    failure.m_Reason,
                    failure.m_Code);
            }
        }
        if (!candidateHandle.has_value())
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::CreateCandidate,
                "could not reserve a unique atomic-file candidate");
        }

        auto discardOpenFile = [](NativeFileHandle& handle) noexcept {
            if (handle.IsValid())
            {
                (void)MarkDeleteByHandle(handle.Get());
                (void)handle.CloseWithoutAllocation();
            }
        };

        checkpoint(AtomicFilePhase::WriteCandidate);
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::ZeroWrite)
        {
            discardOpenFile(*candidateHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::WriteCandidate,
                "injected zero-progress candidate write");
        }
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::ShortWrite)
        {
            const std::size_t prefixLength = request.m_Content.empty()
                ? 0
                : std::max<std::size_t>(1, request.m_Content.size() / 2);
            const NativeFailure partialWrite =
                WriteAll(candidateHandle->Get(), request.m_Content.substr(0, prefixLength));
            discardOpenFile(*candidateHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::WriteCandidate,
                partialWrite.m_Reason.empty()
                    ? "injected short candidate write"
                    : partialWrite.m_Reason,
                partialWrite.m_Code);
        }
        const NativeFailure writeFailure = WriteAll(candidateHandle->Get(), request.m_Content);
        if (!writeFailure.m_Reason.empty())
        {
            discardOpenFile(*candidateHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::WriteCandidate,
                writeFailure.m_Reason,
                writeFailure.m_Code);
        }
        checkpoint(AtomicFilePhase::FlushCandidate);
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::FlushCandidate)
        {
            discardOpenFile(*candidateHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::FlushCandidate,
                "injected candidate flush failure");
        }
        if (::FlushFileBuffers(candidateHandle->Get()) == 0)
        {
            const NativeFailure failure = MakeNativeFailure(
                "could not flush atomic-file candidate",
                ::GetLastError());
            discardOpenFile(*candidateHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::FlushCandidate,
                failure.m_Reason,
                failure.m_Code);
        }
        checkpoint(AtomicFilePhase::CloseCandidate);
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::CloseCandidate)
        {
            discardOpenFile(*candidateHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::CloseCandidate,
                "injected candidate close failure");
        }
        const NativeFailure candidateCloseFailure = candidateHandle->Close();
        if (!candidateCloseFailure.m_Reason.empty())
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::CloseCandidate,
                candidateCloseFailure.m_Reason,
                candidateCloseFailure.m_Code);
        }

        checkpoint(AtomicFilePhase::ReadBackCandidate);
        SnapshotResult candidate = CaptureSnapshot(
            impl->m_Evidence.m_CandidatePath,
            false);
        if (!candidate.m_bSuccess)
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ReadBackCandidate,
                candidate.m_Failure.m_Reason,
                candidate.m_Failure.m_Code);
        }
        impl->m_Evidence.m_Candidate = candidate.m_Evidence;
        impl->m_bOwnsCandidate = true;
        switch (impl->m_TestHooks.m_Fault)
        {
        case AtomicFileTestFault::ReopenCandidate:
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ReadBackCandidate,
                "injected candidate reopen failure");
        case AtomicFileTestFault::ShortRead:
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ReadBackCandidate,
                "injected short candidate read");
        case AtomicFileTestFault::LongRead:
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ReadBackCandidate,
                "injected long candidate read");
        case AtomicFileTestFault::ChangedDuringRead:
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ReadBackCandidate,
                "injected candidate change during read");
        case AtomicFileTestFault::FingerprintCandidate:
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ReadBackCandidate,
                "injected candidate fingerprint failure");
        default:
            break;
        }
        if (candidate.m_Evidence.m_Volume != targetProbe.m_Volume ||
            candidate.m_Content != request.m_Content)
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::ReadBackCandidate,
                "closed candidate bytes or volume changed during read-back");
        }
        if (request.m_Validator)
        {
            checkpoint(AtomicFilePhase::ValidateCandidate);
            const Ant::Status validation = request.m_Validator(candidate.m_Content);
            if (!validation.HasValue())
            {
                return fail(
                    AtomicFileError::ValidationFailed,
                    AtomicFilePhase::ValidateCandidate,
                    "temporary metadata validation failed: " + validation.GetError());
            }
        }
        if (request.m_Operation == AtomicFileOperation::InstallIfAbsent)
        {
            NativeFileHandle retainedCandidate(::CreateFileW(
                impl->m_Evidence.m_CandidatePath.c_str(),
                GENERIC_READ | DELETE,
                FILE_SHARE_READ,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT |
                    FILE_FLAG_SEQUENTIAL_SCAN,
                nullptr));
            if (!retainedCandidate.IsValid())
            {
                const NativeFailure failure = MakeNativeFailure(
                    "could not retain install candidate for same-handle publication",
                    ::GetLastError());
                return fail(
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::ReadBackCandidate,
                    failure.m_Reason,
                    failure.m_Code);
            }
            SnapshotResult retainedSnapshot =
                CaptureSnapshotFromHandle(retainedCandidate.Get());
            if (!retainedSnapshot.m_bSuccess ||
                retainedSnapshot.m_Evidence.m_File != impl->m_Evidence.m_Candidate.m_File ||
                retainedSnapshot.m_Evidence.m_Content !=
                    impl->m_Evidence.m_Candidate.m_Content)
            {
                return fail(
                    AtomicFileError::Conflict,
                    AtomicFilePhase::ReadBackCandidate,
                    "retained install candidate changed before publication");
            }
            impl->m_InstallCandidateHandle = std::move(retainedCandidate);
        }

        const std::wstring backupSuffix = L".ant-backup." + operationText;
        impl->m_Evidence.m_BackupPath =
            targetProbe.m_CanonicalDirectory /
            (siblingStem + backupSuffix);
        impl->m_Evidence.m_RecordPath =
            canonicalRecordDirectory /
            (siblingStem + L".ant-replace." + operationText + L".record");
        if (impl->m_Evidence.m_TargetPath == impl->m_Evidence.m_CandidatePath ||
            impl->m_Evidence.m_TargetPath == impl->m_Evidence.m_BackupPath ||
            impl->m_Evidence.m_TargetPath == impl->m_Evidence.m_RecordPath ||
            impl->m_Evidence.m_CandidatePath == impl->m_Evidence.m_BackupPath ||
            impl->m_Evidence.m_CandidatePath == impl->m_Evidence.m_RecordPath ||
            impl->m_Evidence.m_BackupPath == impl->m_Evidence.m_RecordPath)
        {
            return fail(
                AtomicFileError::UnsupportedAtomicReplace,
                AtomicFilePhase::PersistPreReplaceRecord,
                "atomic-file evidence paths alias one another");
        }

        if (impl->m_TestHooks.m_Fault ==
            AtomicFileTestFault::WriterRecordLimitsExceeded)
        {
            // Materialize a real over-limit serializer input. This exercises
            // the same bounded writer path as production without creating a
            // durable record that the reader would later reject.
            impl->m_Evidence.m_RecordPath = std::filesystem::path(
                std::wstring(AtomicRecordMaxPathUtf8Bytes + 1u, L'r'));
        }
        SerializedRecordHeader serializedRecord =
            SerializeRecordHeader(request.m_Operation, impl->m_Evidence);
        if (serializedRecord.m_Failure != RecordSerializeFailure::None)
        {
            return fail(
                serializedRecord.m_Failure == RecordSerializeFailure::Limits
                    ? AtomicFileError::RecordLimitsExceeded
                    : AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                serializedRecord.m_Failure == RecordSerializeFailure::Limits
                    ? "atomic-file record exceeds fixed parser limits"
                    : serializedRecord.m_Failure ==
                            RecordSerializeFailure::Encoding
                        ? "atomic-file record path could not be encoded as strict UTF-8"
                        : "atomic-file evidence violates the durable record schema");
        }
        std::string recordBytes = std::move(serializedRecord.m_Bytes);

        if (request.m_Operation == AtomicFileOperation::ReplaceExisting)
        {
            NativeFileHandle backupParent = OpenDirectory(targetProbe.m_CanonicalDirectory);
            if (!backupParent.IsValid())
            {
                const NativeFailure failure = MakeNativeFailure(
                    "could not open atomic-file backup parent",
                    ::GetLastError());
                return fail(
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::PersistPreReplaceRecord,
                    failure.m_Reason,
                    failure.m_Code);
            }

            const std::wstring backupLeaf =
                impl->m_Evidence.m_BackupPath.filename().native();
            std::vector<std::byte> backupLinkStorage(
                offsetof(NativeFileLinkInformation, m_FileName) +
                backupLeaf.size() * sizeof(wchar_t));
            std::uint32_t backupLinkError = ERROR_SUCCESS;
            if (!CreateHardLinkFromOpenHandleNoReplace(
                    impl->m_BaselineHandle.Get(),
                    backupParent.Get(),
                    backupLeaf,
                    backupLinkStorage,
                    backupLinkError))
            {
                const bool bConflict = backupLinkError == ERROR_FILE_EXISTS ||
                    backupLinkError == ERROR_ALREADY_EXISTS;
                const NativeFailure failure = MakeNativeFailure(
                    bConflict
                        ? "atomic-file backup pathname was not exclusively available"
                        : "could not reserve exact atomic-file backup",
                    backupLinkError);
                return fail(
                    bConflict ? AtomicFileError::Conflict : AtomicFileError::IoFailure,
                    AtomicFilePhase::PersistPreReplaceRecord,
                    failure.m_Reason,
                    failure.m_Code);
            }

            NativeFileHandle backupHandle(::CreateFileW(
                impl->m_Evidence.m_BackupPath.c_str(),
                GENERIC_READ | DELETE,
                FILE_SHARE_READ | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT |
                    FILE_FLAG_SEQUENTIAL_SCAN,
                nullptr));
            if (!backupHandle.IsValid())
            {
                const NativeFailure failure = MakeNativeFailure(
                    "could not retain exact atomic-file backup",
                    ::GetLastError());
                if (!DeleteExactFile(
                        impl->m_Evidence.m_BackupPath,
                        impl->m_Evidence.m_Baseline))
                {
                    impl->m_Evidence.m_Warnings.emplace_back(
                        "newly reserved backup could not be rebound or safely removed");
                }
                return fail(
                    AtomicFileError::IoFailure,
                    AtomicFilePhase::PersistPreReplaceRecord,
                    failure.m_Reason,
                    failure.m_Code);
            }

            const HandleFacts backupFacts = QueryHandleFacts(backupHandle.Get());
            SnapshotResult backup = CaptureSnapshotFromHandle(backupHandle.Get());
            if (!backupFacts.m_bSuccess || !backupFacts.m_bRegularFile ||
                backupFacts.m_bReparsePoint || !backup.m_bSuccess ||
                backup.m_Evidence.m_CanonicalPath != impl->m_Evidence.m_BackupPath ||
                backup.m_Evidence.m_Volume != impl->m_Evidence.m_Baseline.m_Volume ||
                backup.m_Evidence.m_File != impl->m_Evidence.m_Baseline.m_File ||
                backup.m_Evidence.m_Content != impl->m_Evidence.m_Baseline.m_Content)
            {
                const bool bExactBackup = backup.m_bSuccess &&
                    backup.m_Evidence.m_File == impl->m_Evidence.m_Baseline.m_File &&
                    backup.m_Evidence.m_Content == impl->m_Evidence.m_Baseline.m_Content;
                const NativeFailure closeFailure = backupHandle.Close();
                if (bExactBackup &&
                    !DeleteExactFile(
                        impl->m_Evidence.m_BackupPath,
                        impl->m_Evidence.m_Baseline))
                {
                    impl->m_Evidence.m_Warnings.emplace_back(
                        "newly reserved backup failed exact cleanup after revalidation");
                }
                return fail(
                    AtomicFileError::Conflict,
                    AtomicFilePhase::PersistPreReplaceRecord,
                    backup.m_bSuccess
                        ? "atomic-file backup pathname changed while it was retained"
                        : "could not prove the retained atomic-file backup",
                    closeFailure.m_Code != ERROR_SUCCESS
                        ? closeFailure.m_Code
                        : backup.m_Failure.m_Code);
            }
            impl->m_BackupHandle = std::move(backupHandle);
            impl->m_bOwnsBackup = true;
        }

        std::uint32_t recordCreateError = ERROR_SUCCESS;
        checkpoint(AtomicFilePhase::PersistPreReplaceRecord);
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::CreateRecord)
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                "injected durable record creation failure");
        }
        std::optional<NativeFileHandle> recordHandle;
        NativeFileHandle openedRecord(::CreateFileW(
            impl->m_Evidence.m_RecordPath.c_str(),
            GENERIC_READ | GENERIC_WRITE | DELETE,
            FILE_SHARE_READ,
            nullptr,
            CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
            nullptr));
        if (openedRecord.IsValid())
        {
            recordHandle.emplace(std::move(openedRecord));
        }
        else
        {
            recordCreateError = ::GetLastError();
        }
        if (!recordHandle.has_value())
        {
            const NativeFailure failure = MakeNativeFailure(
                "could not create durable atomic-file record",
                recordCreateError);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                failure.m_Reason,
                failure.m_Code);
        }
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::WriteRecord)
        {
            const std::size_t prefixLength = recordBytes.size() / 2;
            const NativeFailure partialWrite =
                WriteAll(recordHandle->Get(), std::string_view(recordBytes).substr(0, prefixLength));
            discardOpenFile(*recordHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                partialWrite.m_Reason.empty()
                    ? "injected durable record write failure"
                    : partialWrite.m_Reason,
                partialWrite.m_Code);
        }
        const NativeFailure recordWriteFailure = WriteAll(recordHandle->Get(), recordBytes);
        if (!recordWriteFailure.m_Reason.empty())
        {
            discardOpenFile(*recordHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                recordWriteFailure.m_Reason,
                recordWriteFailure.m_Code);
        }
        if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::FlushRecord)
        {
            discardOpenFile(*recordHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                "injected durable record flush failure");
        }
        if (::FlushFileBuffers(recordHandle->Get()) == 0)
        {
            const NativeFailure failure = MakeNativeFailure(
                "could not flush durable atomic-file record",
                ::GetLastError());
            discardOpenFile(*recordHandle);
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                failure.m_Reason,
                failure.m_Code);
        }
        SnapshotResult record = CaptureSnapshotFromHandle(recordHandle->Get());
        if (!record.m_bSuccess || record.m_Evidence.m_Volume != targetProbe.m_Volume ||
            record.m_Content != recordBytes)
        {
            return fail(
                AtomicFileError::IoFailure,
                AtomicFilePhase::PersistPreReplaceRecord,
                record.m_bSuccess
                    ? "durable atomic-file record changed during read-back"
                    : record.m_Failure.m_Reason,
                record.m_Failure.m_Code);
        }
        impl->m_RecordSnapshot = record.m_Evidence;
        impl->m_RecordHandle = std::move(*recordHandle);
        impl->m_bOwnsRecord = true;

        AtomicFileEvidence preNamespaceEvidence = impl->m_Evidence;
        preNamespaceEvidence.m_Warnings.emplace_back(
            "commit processing failed before namespace publication; durable evidence was preserved");
        impl->m_PreNamespaceFailure = MakeResult(
            AtomicFileOutcome::NotCommitted,
            AtomicFileError::ResourceExhausted,
            AtomicFilePhase::FinalRevalidate,
            "commit processing could not continue; durable evidence was preserved",
            preNamespaceEvidence,
            ERROR_NOT_ENOUGH_MEMORY);

        AtomicFileEvidence indeterminateEvidence = impl->m_Evidence;
        indeterminateEvidence.m_Warnings.emplace_back(
            "post-namespace processing failed before publication could be proven; storage reconciliation is required");
        impl->m_PostNamespaceIndeterminateFailure = MakeResult(
            AtomicFileOutcome::Indeterminate,
            AtomicFileError::ResourceExhausted,
            AtomicFilePhase::Reconcile,
            "post-namespace processing failed; durable evidence was preserved for reconciliation",
            indeterminateEvidence,
            ERROR_NOT_ENOUGH_MEMORY);

        AtomicFileEvidence notCommittedEvidence = impl->m_Evidence;
        notCommittedEvidence.m_Warnings.emplace_back(
            "namespace outcome was proven not committed but post-namespace processing failed");
        impl->m_PostNamespaceNotCommittedFailure = MakeResult(
            AtomicFileOutcome::NotCommitted,
            AtomicFileError::ResourceExhausted,
            AtomicFilePhase::PersistObservedOutcome,
            "namespace outcome was proven not committed; post-namespace processing did not complete",
            notCommittedEvidence,
            ERROR_NOT_ENOUGH_MEMORY);

        AtomicFileEvidence committedEvidence = impl->m_Evidence;
        committedEvidence.m_ObservedTarget = impl->m_Evidence.m_Candidate;
        committedEvidence.m_ObservedTarget.m_CanonicalPath =
            impl->m_Evidence.m_TargetPath;
        committedEvidence.m_Warnings.emplace_back(
            "candidate publication was proven but post-namespace processing failed; durable evidence was preserved");
        impl->m_PostNamespaceCommittedFailure = MakeResult(
            AtomicFileOutcome::Committed,
            AtomicFileError::None,
            AtomicFilePhase::PersistObservedOutcome,
            "candidate publication was proven; durable evidence was preserved for restart cleanup",
            committedEvidence,
            ERROR_NOT_ENOUGH_MEMORY);

        return Ant::Success<PreparedAtomicFile, AtomicFileResult>(
            PreparedAtomicFile(std::move(impl)));
#endif
    }

    AtomicFileCommitResult AtomicFileWriter::Commit(
        PreparedAtomicFile&& prepared) noexcept
    {
        ExactObjectRemovalCapability installedRemoval;
        AtomicFileResult ordinaryResult = [&prepared, &installedRemoval]() -> AtomicFileResult {
        if (prepared.m_Impl == nullptr)
        {
            AtomicFileResult emptyResult;
            emptyResult.m_Outcome = AtomicFileOutcome::NotCommitted;
            emptyResult.m_Error = AtomicFileError::IoFailure;
            emptyResult.m_Phase = AtomicFilePhase::FinalRevalidate;
            return emptyResult;
        }

        Ant::UniquePtr<PreparedAtomicFile::Impl> impl = std::move(prepared.m_Impl);
        bool bNamespaceMutationMayHaveOccurred = false;
        bool bCandidatePublicationProven = false;
        bool bNotCommittedProven = false;
        AtomicFileError notCommittedError = AtomicFileError::ResourceExhausted;
        Ant::UniquePtr<ExactObjectRemovalCapability::Impl> installRemoval;
#if defined(_WIN32)
        auto preserveAfterException =
            [&](AtomicFileError failureError) noexcept -> AtomicFileResult {
            if (bCandidatePublicationProven &&
                impl->m_Operation == AtomicFileOperation::InstallIfAbsent &&
                !installedRemoval.IsValid() && installRemoval != nullptr &&
                impl->m_InstallCandidateHandle.IsValid())
            {
                installRemoval->m_Handle = std::move(impl->m_InstallCandidateHandle);
                installedRemoval =
                    ExactObjectRemovalCapability(std::move(installRemoval));
            }
            else if (!bCandidatePublicationProven)
            {
                installedRemoval = ExactObjectRemovalCapability{};
            }

            AtomicFileResult result = bCandidatePublicationProven
                ? std::move(impl->m_PostNamespaceCommittedFailure)
                : bNotCommittedProven
                    ? std::move(impl->m_PostNamespaceNotCommittedFailure)
                    : bNamespaceMutationMayHaveOccurred
                        ? std::move(impl->m_PostNamespaceIndeterminateFailure)
                        : std::move(impl->m_PreNamespaceFailure);
            if (bNotCommittedProven)
            {
                result.m_Error = notCommittedError;
                result.m_Evidence.m_ObservedTarget =
                    std::move(impl->m_Evidence.m_ObservedTarget);
            }
            if (failureError != AtomicFileError::ResourceExhausted)
            {
                result.m_Error = bCandidatePublicationProven
                    ? AtomicFileError::None
                    : bNotCommittedProven
                        ? notCommittedError
                        : AtomicFileError::IoFailure;
                result.m_NativeError = ERROR_GEN_FAILURE;
            }

            impl->m_bOwnsCandidate = false;
            impl->m_bOwnsBackup = false;
            impl->m_bOwnsRecord = false;
            impl.reset();
            return result;
        };
#endif

        try
        {
        auto checkpoint = [&](AtomicFilePhase phase) noexcept {
            if (impl->m_TestHooks.m_Checkpoint != nullptr)
            {
                impl->m_TestHooks.m_Checkpoint(
                    impl->m_TestHooks.m_CheckpointContext,
                    phase);
            }
        };

#if !defined(_WIN32)
        AtomicFileResult unsupported = MakeResult(
            AtomicFileOutcome::NotCommitted,
            AtomicFileError::UnsupportedAtomicReplace,
            AtomicFilePhase::NamespaceReplace,
            "no proven atomic replacement backend is available on this platform",
            impl->m_Evidence);
        impl.reset();
        return unsupported;
#else
        auto observeTarget = [&]() -> bool {
            SnapshotResult observed = CaptureSnapshot(impl->m_Evidence.m_TargetPath, false);
            if (!observed.m_bSuccess)
            {
                return false;
            }
            impl->m_Evidence.m_ObservedTarget = std::move(observed.m_Evidence);
            return true;
        };

        auto finish = [&](AtomicFileOutcome outcome,
                          AtomicFileError error,
                          std::uint32_t nativeError,
                          std::string reason) -> AtomicFileResult {
            impl->m_BaselineHandle = NativeFileHandle{};
            impl->m_InstallCandidateHandle = NativeFileHandle{};
            impl->m_InstallTargetParentHandle = NativeFileHandle{};

            if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::PersistOutcome)
            {
                impl->m_Evidence.m_Warnings.emplace_back(
                    "injected durable outcome persistence failure");
                impl->m_bOwnsCandidate = false;
                impl->m_bOwnsBackup = false;
                impl->m_bOwnsRecord = false;
                AtomicFileResult result = MakeResult(
                    outcome,
                    error,
                    AtomicFilePhase::PersistObservedOutcome,
                    std::move(reason),
                    impl->m_Evidence,
                    nativeError);
                impl.reset();
                return result;
            }

            checkpoint(AtomicFilePhase::PersistObservedOutcome);
            AppendFrameResult appended = AppendOutcomeFrame(
                impl->m_RecordHandle,
                impl->m_RecordSnapshot,
                outcome,
                error,
                AtomicFilePhase::PersistObservedOutcome,
                nativeError);
            if (!appended.m_bSuccess)
            {
                impl->m_Evidence.m_Warnings.emplace_back(appended.m_Failure.m_Reason);
                impl->m_bOwnsCandidate = false;
                impl->m_bOwnsBackup = false;
                impl->m_bOwnsRecord = false;
                AtomicFileResult result = MakeResult(
                    outcome,
                    error,
                    AtomicFilePhase::PersistObservedOutcome,
                    std::move(reason),
                    impl->m_Evidence,
                    nativeError);
                impl.reset();
                return result;
            }
            impl->m_RecordSnapshot = appended.m_RecordSnapshot;

            if (outcome == AtomicFileOutcome::Indeterminate)
            {
                impl->m_Evidence.m_Warnings.emplace_back(
                    "storage reconciliation required; provisional evidence was preserved");
                impl->m_bOwnsCandidate = false;
                impl->m_bOwnsBackup = false;
                impl->m_bOwnsRecord = false;
                AtomicFileResult result = MakeResult(
                    outcome,
                    error,
                    AtomicFilePhase::Reconcile,
                    std::move(reason),
                    impl->m_Evidence,
                    nativeError);
                impl.reset();
                return result;
            }

            checkpoint(AtomicFilePhase::Cleanup);
            bool bCleanupComplete = true;
            if (impl->m_TestHooks.m_Fault == AtomicFileTestFault::Cleanup)
            {
                bCleanupComplete = false;
                impl->m_Evidence.m_Warnings.emplace_back("injected evidence cleanup failure");
            }
            else
            {
                if (outcome == AtomicFileOutcome::Committed)
                {
                    impl->m_bOwnsCandidate = false;
                }
                else if (impl->m_bOwnsCandidate)
                {
                    if (DeleteExactFile(
                            impl->m_Evidence.m_CandidatePath,
                            impl->m_Evidence.m_Candidate))
                    {
                        impl->m_bOwnsCandidate = false;
                    }
                    else
                    {
                        bCleanupComplete = false;
                        impl->m_Evidence.m_Warnings.emplace_back(
                            "candidate cleanup identity or hash did not match");
                    }
                }

                if (impl->m_bOwnsBackup)
                {
                    if (!impl->m_Evidence.m_Baseline.m_bPresent ||
                        !DeleteExactOpenHandle(
                            impl->m_BackupHandle,
                            impl->m_Evidence.m_Baseline,
                            impl->m_Evidence.m_BackupPath))
                    {
                        bCleanupComplete = false;
                        impl->m_Evidence.m_Warnings.emplace_back(
                            "backup cleanup identity, hash, path, or native disposition did not match");
                    }
                    else
                    {
                        impl->m_bOwnsBackup = false;
                    }
                }
            }

            // The second Cleanup occurrence brackets participant cleanup from
            // durable-record cleanup for real process kill/restart tests.
            checkpoint(AtomicFilePhase::Cleanup);
            if (bCleanupComplete && impl->m_bOwnsRecord)
            {
                if (DeleteExactOpenHandle(
                        impl->m_RecordHandle,
                        impl->m_RecordSnapshot,
                        impl->m_Evidence.m_RecordPath))
                {
                    impl->m_bOwnsRecord = false;
                }
                else
                {
                    bCleanupComplete = false;
                    impl->m_Evidence.m_Warnings.emplace_back(
                        "durable record cleanup identity or hash did not match");
                }
            }
            if (!bCleanupComplete)
            {
                impl->m_bOwnsCandidate = false;
                impl->m_bOwnsBackup = false;
                impl->m_bOwnsRecord = false;
            }

            if (impl->m_TestHooks.m_Fault ==
                AtomicFileTestFault::PostNotCommittedCleanupResourceExhausted)
            {
                throw std::bad_alloc{};
            }

            AtomicFileResult result = MakeResult(
                outcome,
                error,
                AtomicFilePhase::Cleanup,
                std::move(reason),
                impl->m_Evidence,
                nativeError);
            impl.reset();
            return result;
        };

        checkpoint(AtomicFilePhase::FinalRevalidate);
        BOOL nativeSucceeded = FALSE;
        std::uint32_t nativeError = ERROR_SUCCESS;
        std::vector<std::byte> installRenameStorage;
        std::wstring installTargetLeaf;
        FileSnapshotEvidence prebuiltInstallObservedTarget;
        if (impl->m_Operation == AtomicFileOperation::InstallIfAbsent)
        {
            if (impl->m_TestHooks.m_Fault ==
                AtomicFileTestFault::InstallTargetLeafResourceExhausted)
            {
                throw std::bad_alloc{};
            }
            installTargetLeaf =
                impl->m_Evidence.m_TargetPath.filename().native();
            installRemoval = Ant::MakeUnique<ExactObjectRemovalCapability::Impl>();
            installRemoval->m_ExpectedIdentity = impl->m_Evidence.m_Candidate.m_File;
            installRemoval->m_ExpectedContent = impl->m_Evidence.m_Candidate.m_Content;
            installRemoval->m_ExpectedPath = impl->m_Evidence.m_TargetPath;
            installRemoval->m_TestFault = impl->m_TestHooks.m_Fault;
            installRemoval->m_ReadBuffer.resize(static_cast<std::size_t>(
                impl->m_Evidence.m_Candidate.m_Content.m_ByteCount));
            installRemoval->m_FinalPathBuffer.resize(
                std::max(
                    impl->m_Evidence.m_CandidatePath.native().size(),
                    impl->m_Evidence.m_TargetPath.native().size()) +
                CanonicalPathBufferSlack);
            prebuiltInstallObservedTarget = impl->m_Evidence.m_Candidate;
            prebuiltInstallObservedTarget.m_CanonicalPath =
                impl->m_Evidence.m_TargetPath;
            AtomicFileEvidence removalEvidence = impl->m_Evidence;
            removalEvidence.m_ObservedTarget = prebuiltInstallObservedTarget;
            installRemoval->m_Result = MakeResult(
                AtomicFileOutcome::NotCommitted,
                AtomicFileError::IoFailure,
                AtomicFilePhase::Cleanup,
                "exact-object removal did not complete",
                removalEvidence);
            installRenameStorage.resize(
                offsetof(NativeFileRenameInformation, m_FileName) +
                installTargetLeaf.size() * sizeof(wchar_t));
        }
        if (impl->m_Operation == AtomicFileOperation::ReplaceExisting)
        {
            const HandleFacts backupFacts =
                QueryHandleFacts(impl->m_BackupHandle.Get());
            SnapshotResult retainedBackup =
                CaptureSnapshotFromHandle(impl->m_BackupHandle.Get());
            if (!backupFacts.m_bSuccess || !backupFacts.m_bRegularFile ||
                backupFacts.m_bReparsePoint || !retainedBackup.m_bSuccess ||
                retainedBackup.m_Evidence.m_Volume !=
                    impl->m_Evidence.m_Baseline.m_Volume ||
                retainedBackup.m_Evidence.m_File !=
                    impl->m_Evidence.m_Baseline.m_File ||
                retainedBackup.m_Evidence.m_Content !=
                    impl->m_Evidence.m_Baseline.m_Content)
            {
                return finish(
                    AtomicFileOutcome::NotCommitted,
                    AtomicFileError::Conflict,
                    retainedBackup.m_Failure.m_Code,
                    "retained atomic-file backup changed before replacement");
            }
            SnapshotResult current = CaptureSnapshot(impl->m_Evidence.m_TargetPath, false);
            if (!current.m_bSuccess ||
                current.m_Evidence.m_CanonicalPath != impl->m_Evidence.m_Baseline.m_CanonicalPath ||
                current.m_Evidence.m_Volume != impl->m_Evidence.m_Baseline.m_Volume ||
                current.m_Evidence.m_File != impl->m_Evidence.m_Baseline.m_File ||
                current.m_Evidence.m_Content != impl->m_Evidence.m_Baseline.m_Content)
            {
                if (current.m_bSuccess)
                {
                    impl->m_Evidence.m_ObservedTarget = current.m_Evidence;
                }
                return finish(
                    AtomicFileOutcome::NotCommitted,
                    AtomicFileError::Conflict,
                    current.m_Failure.m_Code,
                    "atomic-file baseline changed before replacement");
            }

            checkpoint(AtomicFilePhase::NamespaceReplace);
            bNamespaceMutationMayHaveOccurred = true;
            if (impl->m_TestHooks.m_Fault ==
                    AtomicFileTestFault::NamespaceNotCommitted ||
                impl->m_TestHooks.m_Fault ==
                    AtomicFileTestFault::PostNotCommittedCleanupResourceExhausted)
            {
                nativeSucceeded = FALSE;
                nativeError = ERROR_ACCESS_DENIED;
            }
            else if (impl->m_TestHooks.m_Fault ==
                     AtomicFileTestFault::NamespaceIndeterminate)
            {
                NativeFileHandle targetLink(::CreateFileW(
                    impl->m_Evidence.m_TargetPath.c_str(),
                    GENERIC_READ | DELETE,
                    FILE_SHARE_READ | FILE_SHARE_DELETE,
                    nullptr,
                    OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT |
                        FILE_FLAG_SEQUENTIAL_SCAN,
                    nullptr));
                if (!targetLink.IsValid())
                {
                    nativeError = ::GetLastError();
                }
                else
                {
                    const ExactDispositionResult removed = DisposeExactOpenHandle(
                        targetLink,
                        impl->m_Evidence.m_TargetPath,
                        impl->m_Evidence.m_Baseline.m_File);
                    if (!removed.m_bRemoved)
                    {
                        nativeError = removed.m_NativeError;
                    }
                    else
                    {
                        std::uint32_t createError = ERROR_SUCCESS;
                        std::optional<NativeFileHandle> unknownTarget = CreateExclusiveFile(
                            impl->m_Evidence.m_TargetPath,
                            FILE_ATTRIBUTE_NORMAL,
                            createError);
                        if (!unknownTarget.has_value())
                        {
                            nativeError = createError;
                        }
                        else
                        {
                            constexpr std::string_view UnknownBytes =
                                "injected-unknown-target";
                            const NativeFailure unknownWrite =
                                WriteAll(unknownTarget->Get(), UnknownBytes);
                            if (!unknownWrite.m_Reason.empty() ||
                                ::FlushFileBuffers(unknownTarget->Get()) == 0)
                            {
                                nativeError = unknownWrite.m_Code != 0
                                    ? unknownWrite.m_Code
                                    : ::GetLastError();
                            }
                            else
                            {
                                const NativeFailure unknownClose = unknownTarget->Close();
                                nativeError = unknownClose.m_Code != 0
                                    ? unknownClose.m_Code
                                    : ERROR_GEN_FAILURE;
                            }
                        }
                    }
                }
                nativeSucceeded = FALSE;
                if (nativeError == ERROR_SUCCESS)
                {
                    nativeError = ERROR_GEN_FAILURE;
                }
            }
            else if (impl->m_TestHooks.m_Fault ==
                     AtomicFileTestFault::NamespaceFailureAfterReplacement)
            {
                const BOOL replacementCompleted = ::ReplaceFileW(
                    impl->m_Evidence.m_TargetPath.c_str(),
                    impl->m_Evidence.m_CandidatePath.c_str(),
                    nullptr,
                    REPLACEFILE_IGNORE_MERGE_ERRORS,
                    nullptr,
                    nullptr);
                nativeSucceeded = FALSE;
                nativeError = replacementCompleted != FALSE
                    ? ERROR_GEN_FAILURE
                    : ::GetLastError();
            }
            else
            {
                nativeSucceeded = ::ReplaceFileW(
                    impl->m_Evidence.m_TargetPath.c_str(),
                    impl->m_Evidence.m_CandidatePath.c_str(),
                    nullptr,
                    REPLACEFILE_IGNORE_MERGE_ERRORS,
                    nullptr,
                    nullptr);
                if (nativeSucceeded == FALSE)
                {
                    nativeError = ::GetLastError();
                }
            }
        }
        else
        {
            const DWORD attributes =
                ::GetFileAttributesW(impl->m_Evidence.m_TargetPath.c_str());
            const DWORD absenceError = attributes == INVALID_FILE_ATTRIBUTES
                ? ::GetLastError()
                : ERROR_SUCCESS;
            if (attributes != INVALID_FILE_ATTRIBUTES)
            {
                (void)observeTarget();
                return finish(
                    AtomicFileOutcome::NotCommitted,
                    AtomicFileError::Conflict,
                    ERROR_FILE_EXISTS,
                    "install-if-absent target appeared before publication");
            }
            if (absenceError != ERROR_FILE_NOT_FOUND && absenceError != ERROR_PATH_NOT_FOUND)
            {
                return finish(
                    AtomicFileOutcome::NotCommitted,
                    AtomicFileError::IoFailure,
                    absenceError,
                    "could not revalidate install-if-absent target absence");
            }

            checkpoint(AtomicFilePhase::NamespaceReplace);
            bNamespaceMutationMayHaveOccurred = true;
            nativeSucceeded = RenameOpenHandleNoReplace(
                impl->m_InstallCandidateHandle.Get(),
                impl->m_InstallTargetParentHandle.Get(),
                std::wstring_view(installTargetLeaf),
                installRenameStorage,
                nativeError)
                ? TRUE
                : FALSE;
        }

        if (impl->m_TestHooks.m_Fault ==
            AtomicFileTestFault::PostNamespaceResourceExhausted)
        {
            throw std::bad_alloc{};
        }

        bool bObservedTarget = false;
        bool bInstallHandleVerificationFailed = false;
        if (impl->m_Operation == AtomicFileOperation::InstallIfAbsent &&
            impl->m_InstallCandidateHandle.IsValid())
        {
            bObservedTarget = VerifyExactOpenHandleWithoutAllocation(
                impl->m_InstallCandidateHandle.Get(),
                installRemoval->m_ExpectedIdentity,
                installRemoval->m_ExpectedContent,
                installRemoval->m_ExpectedPath,
                installRemoval->m_ReadBuffer,
                installRemoval->m_FinalPathBuffer);
            if (bObservedTarget)
            {
                impl->m_Evidence.m_ObservedTarget =
                    std::move(prebuiltInstallObservedTarget);
            }
            bInstallHandleVerificationFailed = !bObservedTarget;
        }
        else
        {
            bObservedTarget = observeTarget();
        }
        if (bObservedTarget &&
            impl->m_Evidence.m_ObservedTarget.m_File ==
                impl->m_Evidence.m_Candidate.m_File &&
            impl->m_Evidence.m_ObservedTarget.m_Content ==
                impl->m_Evidence.m_Candidate.m_Content)
        {
            bCandidatePublicationProven = true;
            if (impl->m_TestHooks.m_Fault ==
                AtomicFileTestFault::PostCandidateProofResourceExhausted)
            {
                throw std::bad_alloc{};
            }
            if (impl->m_Operation == AtomicFileOperation::InstallIfAbsent &&
                installRemoval != nullptr)
            {
                installRemoval->m_Handle = std::move(impl->m_InstallCandidateHandle);
                installedRemoval = ExactObjectRemovalCapability(std::move(installRemoval));
            }
            return finish(
                AtomicFileOutcome::Committed,
                AtomicFileError::None,
                nativeSucceeded != FALSE ? 0u : nativeError,
                nativeSucceeded != FALSE
                    ? std::string{}
                    : "namespace call reported failure but candidate publication was proven");
        }

        if (bInstallHandleVerificationFailed)
        {
            impl->m_Evidence.m_Warnings.emplace_back(
                "same-handle install could not prove the exact final path, identity, and content");
            if (nativeSucceeded == FALSE)
            {
                bObservedTarget = observeTarget();
            }
        }

        if (impl->m_Operation == AtomicFileOperation::ReplaceExisting &&
            bObservedTarget &&
            impl->m_Evidence.m_ObservedTarget.m_File ==
                impl->m_Evidence.m_Baseline.m_File &&
            impl->m_Evidence.m_ObservedTarget.m_Content ==
                impl->m_Evidence.m_Baseline.m_Content)
        {
            bNotCommittedProven = true;
            notCommittedError = AtomicFileError::IoFailure;
            return finish(
                AtomicFileOutcome::NotCommitted,
                AtomicFileError::IoFailure,
                nativeError,
                "could not replace atomic file; baseline remains authoritative");
        }
        if (impl->m_Operation == AtomicFileOperation::InstallIfAbsent &&
            bObservedTarget &&
            (impl->m_Evidence.m_ObservedTarget.m_File !=
                 impl->m_Evidence.m_Candidate.m_File ||
             impl->m_Evidence.m_ObservedTarget.m_Content !=
                 impl->m_Evidence.m_Candidate.m_Content))
        {
            bNotCommittedProven = true;
            notCommittedError = AtomicFileError::Conflict;
            return finish(
                AtomicFileOutcome::NotCommitted,
                AtomicFileError::Conflict,
                nativeError,
                "install-if-absent found a foreign target and preserved it");
        }

        return finish(
            AtomicFileOutcome::Indeterminate,
            AtomicFileError::IoFailure,
            nativeError,
            "atomic-file namespace outcome could not be resolved from identity and content evidence");
#endif
        }
        catch (const std::bad_alloc&)
        {
#if defined(_WIN32)
            return preserveAfterException(AtomicFileError::ResourceExhausted);
#else
            AtomicFileResult result;
            result.m_Outcome = AtomicFileOutcome::NotCommitted;
            result.m_Error = AtomicFileError::ResourceExhausted;
            result.m_Phase = AtomicFilePhase::FinalRevalidate;
            return result;
#endif
        }
        catch (...)
        {
#if defined(_WIN32)
            return preserveAfterException(AtomicFileError::IoFailure);
#else
            AtomicFileResult result;
            result.m_Outcome = AtomicFileOutcome::NotCommitted;
            result.m_Error = AtomicFileError::IoFailure;
            result.m_Phase = AtomicFilePhase::FinalRevalidate;
            return result;
#endif
        }
        }();
        return AtomicFileCommitResult{
            .m_Result = std::move(ordinaryResult),
            .m_InstalledObjectRemoval = std::move(installedRemoval),
        };
    }

    AtomicFileCommitResult AtomicFileWriter::Write(
        const AtomicFileRequest& request) noexcept
    {
        try
        {
            AtomicFilePrepareResult prepared = Prepare(request);
            if (!prepared.HasValue())
            {
                return AtomicFileCommitResult{
                    .m_Result = std::move(prepared.GetError()),
                    .m_InstalledObjectRemoval = {},
                };
            }
            return Commit(std::move(prepared.GetValue()));
        }
        catch (const std::bad_alloc&)
        {
            AtomicFileResult result;
            result.m_Outcome = AtomicFileOutcome::NotCommitted;
            result.m_Error = AtomicFileError::ResourceExhausted;
            result.m_Phase = AtomicFilePhase::ProbeBackend;
            return AtomicFileCommitResult{.m_Result = std::move(result)};
        }
        catch (...)
        {
            AtomicFileResult result;
            result.m_Outcome = AtomicFileOutcome::NotCommitted;
            result.m_Error = AtomicFileError::IoFailure;
            result.m_Phase = AtomicFilePhase::ProbeBackend;
            return AtomicFileCommitResult{.m_Result = std::move(result)};
        }
    }
}
