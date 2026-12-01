#include "IO/AtomicFileWriter.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <string>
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
#include <winioctl.h>
#undef GetObject
#endif

namespace
{
    struct AuthorizationCapture final
    {
        bool m_bAccept = true;
        std::size_t m_CallCount = 0;
        Ant::IO::AtomicPathAuthorizationView m_View;
    };

    bool CaptureAuthorization(
        void* context,
        const Ant::IO::AtomicPathAuthorizationView& view) noexcept
    {
        auto& capture = *static_cast<AuthorizationCapture*>(context);
        ++capture.m_CallCount;
        capture.m_View = view;
        return capture.m_bAccept;
    }

    Ant::IO::AtomicPathAuthorizationResult AuthorizeTestPath(
        const std::filesystem::path& path,
        Ant::IO::AtomicPathRole role,
        Ant::IO::AtomicPathExpectedState expectedState,
        Ant::IO::AtomicPathPurpose purpose,
        AuthorizationCapture& capture,
        Ant::IO::AtomicFileTestFault testFault = Ant::IO::AtomicFileTestFault::None)
    {
        Ant::IO::AtomicPathAuthorizationRequest request;
        request.m_Path = path;
        request.m_Role = role;
        request.m_ExpectedState = expectedState;
        request.m_Purpose = purpose;
        request.m_Context = &capture;
        request.m_Authorize = &CaptureAuthorization;
        request.m_TestFault = testFault;
        return Ant::IO::AtomicFileWriter::AuthorizePath(request);
    }

    class ScopedAtomicFileDirectory final
    {
    public:
        ScopedAtomicFileDirectory()
            : ScopedAtomicFileDirectory(std::filesystem::temp_directory_path())
        {
        }

        explicit ScopedAtomicFileDirectory(const std::filesystem::path& root)
            : m_Path(
                  root /
                  ("AntAtomicFileWriterTests-" +
                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
        {
            std::filesystem::create_directories(m_Path);
        }

        ~ScopedAtomicFileDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(m_Path, error);
        }

        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept { return m_Path; }

    private:
        std::filesystem::path m_Path;
    };

    std::string ReadWholeFile(const std::filesystem::path& path)
    {
#if defined(_WIN32)
        const HANDLE handle = ::CreateFileW(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
            nullptr);
        REQUIRE(handle != INVALID_HANDLE_VALUE);
        LARGE_INTEGER size{};
        REQUIRE(::GetFileSizeEx(handle, &size) != 0);
        REQUIRE(size.QuadPart >= 0);
        REQUIRE(static_cast<std::uint64_t>(size.QuadPart) <=
                std::numeric_limits<std::size_t>::max());
        std::string bytes(static_cast<std::size_t>(size.QuadPart), '\0');
        std::size_t offset = 0;
        while (offset < bytes.size())
        {
            DWORD read = 0;
            const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
                bytes.size() - offset,
                std::numeric_limits<DWORD>::max()));
            REQUIRE(::ReadFile(
                        handle,
                        bytes.data() + offset,
                        requested,
                        &read,
                        nullptr) != 0);
            REQUIRE(read != 0);
            offset += read;
        }
        REQUIRE(::CloseHandle(handle) != 0);
        return bytes;
#else
        std::ifstream input(path, std::ios::binary);
        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
#endif
    }

    void WriteWholeFile(const std::filesystem::path& path, std::string_view bytes)
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        output.close();
        REQUIRE(output.good());
    }

    std::uint32_t ReadLittleUint32(std::string_view bytes, std::size_t offset)
    {
        REQUIRE(offset <= bytes.size());
        REQUIRE(bytes.size() - offset >= 4);
        std::uint32_t value = 0;
        for (std::size_t index = 0; index < 4; ++index)
        {
            value |= static_cast<std::uint32_t>(
                         static_cast<std::uint8_t>(bytes[offset + index]))
                << (index * 8u);
        }
        return value;
    }

    void WriteLittleUint32(std::string& bytes, std::size_t offset, std::uint32_t value)
    {
        REQUIRE(offset <= bytes.size());
        REQUIRE(bytes.size() - offset >= 4);
        for (std::size_t index = 0; index < 4; ++index)
        {
            bytes[offset + index] =
                static_cast<char>((value >> (index * 8u)) & 0xffu);
        }
    }

    void AppendLittleUint32(std::string& bytes, std::uint32_t value)
    {
        for (std::size_t index = 0; index < 4; ++index)
        {
            bytes.push_back(static_cast<char>((value >> (index * 8u)) & 0xffu));
        }
    }

    void AppendSha256(std::string& bytes, std::string_view protectedPrefix)
    {
        const Ant::IO::ContentFingerprint fingerprint =
            Ant::IO::AtomicFileWriter::ComputeFingerprint(protectedPrefix);
        bytes.append(
            reinterpret_cast<const char*>(fingerprint.m_Sha256.data()),
            fingerprint.m_Sha256.size());
    }

    void RechecksumAtomicRecordHeader(std::string& bytes)
    {
        const std::uint32_t payloadLength = ReadLittleUint32(bytes, 12);
        const std::size_t checksumOffset = 16u + payloadLength;
        REQUIRE(checksumOffset <= bytes.size());
        bytes.resize(checksumOffset);
        const std::string protectedPrefix = bytes;
        AppendSha256(bytes, protectedPrefix);
    }

    std::string MakeAtomicOutcomeFrame(
        Ant::IO::AtomicFileError error = Ant::IO::AtomicFileError::None,
        Ant::IO::AtomicFilePhase phase = Ant::IO::AtomicFilePhase::Reconcile,
        Ant::IO::AtomicFileOutcome outcome = Ant::IO::AtomicFileOutcome::NotCommitted,
        std::uint32_t nativeError = 0)
    {
        std::string frame("AFRM", 4);
        AppendLittleUint32(frame, 7);
        frame.push_back(static_cast<char>(phase));
        frame.push_back(static_cast<char>(outcome));
        frame.push_back(static_cast<char>(error));
        AppendLittleUint32(frame, nativeError);
        const std::string protectedPrefix = frame;
        AppendSha256(frame, protectedPrefix);
        return frame;
    }

    std::size_t AtomicRecordRoleCountOffset(std::string_view bytes)
    {
        constexpr std::size_t PayloadOffset = 16;
        constexpr std::size_t GuidAndOperationBytes = 17;
        const std::size_t backendLengthOffset = PayloadOffset + GuidAndOperationBytes;
        const std::uint32_t backendLength =
            ReadLittleUint32(bytes, backendLengthOffset);
        return backendLengthOffset + 4u + backendLength;
    }

    std::size_t AtomicRecordBaselineSnapshotOffset(std::string_view bytes)
    {
        const std::size_t roleCountOffset = AtomicRecordRoleCountOffset(bytes);
        const std::uint32_t roleCount = ReadLittleUint32(bytes, roleCountOffset);
        std::size_t cursor = roleCountOffset + 4u;
        for (std::uint32_t index = 0; index < roleCount; ++index)
        {
            REQUIRE(cursor < bytes.size());
            ++cursor;
            const std::uint32_t pathLength = ReadLittleUint32(bytes, cursor);
            cursor += 4u;
            REQUIRE(pathLength <= bytes.size() - cursor);
            cursor += pathLength;
        }
        return cursor;
    }

    struct AtomicRecordSnapshotLayout final
    {
        std::size_t m_Present = 0;
        std::size_t m_PathLength = 0;
        std::size_t m_Path = 0;
        std::size_t m_Volume = 0;
        std::size_t m_FileVolume = 0;
        std::size_t m_FileIdentity = 0;
        std::size_t m_ContentByteCount = 0;
        std::size_t m_ContentSha = 0;
        std::size_t m_End = 0;
    };

    AtomicRecordSnapshotLayout ReadAtomicRecordSnapshotLayout(
        std::string_view bytes,
        std::size_t snapshotOffset)
    {
        REQUIRE(snapshotOffset < bytes.size());
        AtomicRecordSnapshotLayout layout;
        layout.m_Present = snapshotOffset;
        layout.m_PathLength = snapshotOffset + 1u;
        const std::uint32_t pathLength =
            ReadLittleUint32(bytes, layout.m_PathLength);
        layout.m_Path = layout.m_PathLength + 4u;
        REQUIRE(pathLength <= bytes.size() - layout.m_Path);
        layout.m_Volume = layout.m_Path + pathLength;
        layout.m_FileVolume = layout.m_Volume + 16u;
        layout.m_FileIdentity = layout.m_FileVolume + 16u;
        layout.m_ContentByteCount = layout.m_FileIdentity + 16u;
        layout.m_ContentSha = layout.m_ContentByteCount + 8u;
        layout.m_End = layout.m_ContentSha + 32u;
        REQUIRE(layout.m_End <= bytes.size());
        return layout;
    }

    std::size_t AtomicRecordCandidateSnapshotOffset(std::string_view bytes)
    {
        return ReadAtomicRecordSnapshotLayout(
                   bytes,
                   AtomicRecordBaselineSnapshotOffset(bytes))
            .m_End;
    }

    void MakeAtomicRecordSnapshotAbsent(
        std::string& bytes,
        std::size_t snapshotOffset)
    {
        const AtomicRecordSnapshotLayout layout =
            ReadAtomicRecordSnapshotLayout(bytes, snapshotOffset);
        bytes[layout.m_Present] = '\0';
        std::fill(
            bytes.begin() + static_cast<std::ptrdiff_t>(layout.m_FileVolume),
            bytes.begin() + static_cast<std::ptrdiff_t>(layout.m_End),
            '\0');
        RechecksumAtomicRecordHeader(bytes);
    }

    std::string ReplaceAtomicRecordSnapshotPath(
        std::string_view bytes,
        std::size_t snapshotOffset,
        std::string_view replacement)
    {
        const AtomicRecordSnapshotLayout layout =
            ReadAtomicRecordSnapshotLayout(bytes, snapshotOffset);
        const std::uint32_t oldPayloadLength = ReadLittleUint32(bytes, 12);
        const std::size_t payloadEnd = 16u + oldPayloadLength;
        REQUIRE(layout.m_End <= payloadEnd);
        REQUIRE(replacement.size() <= std::numeric_limits<std::uint32_t>::max());

        std::string result(bytes.substr(0, layout.m_PathLength));
        AppendLittleUint32(result, static_cast<std::uint32_t>(replacement.size()));
        result.append(replacement);
        result.append(bytes.substr(layout.m_Volume, payloadEnd - layout.m_Volume));
        WriteLittleUint32(
            result,
            12,
            static_cast<std::uint32_t>(result.size() - 16u));
        RechecksumAtomicRecordHeader(result);
        return result;
    }

    std::string ReplaceFirstAtomicRecordPath(
        std::string_view bytes,
        std::string_view replacement)
    {
        const std::uint32_t oldPayloadLength = ReadLittleUint32(bytes, 12);
        const std::size_t payloadEnd = 16u + oldPayloadLength;
        const std::size_t roleCountOffset = AtomicRecordRoleCountOffset(bytes);
        const std::size_t pathLengthOffset = roleCountOffset + 4u + 1u;
        const std::uint32_t oldPathLength =
            ReadLittleUint32(bytes, pathLengthOffset);
        const std::size_t oldPathEnd = pathLengthOffset + 4u + oldPathLength;
        REQUIRE(oldPathEnd <= payloadEnd);
        REQUIRE(replacement.size() <= std::numeric_limits<std::uint32_t>::max());

        std::string result(bytes.substr(0, pathLengthOffset));
        AppendLittleUint32(result, static_cast<std::uint32_t>(replacement.size()));
        result.append(replacement);
        result.append(bytes.substr(oldPathEnd, payloadEnd - oldPathEnd));
        REQUIRE(result.size() >= 16);
        WriteLittleUint32(
            result,
            12,
            static_cast<std::uint32_t>(result.size() - 16u));
        RechecksumAtomicRecordHeader(result);
        return result;
    }

    std::string ReplaceAtomicRecordRolePath(
        std::string_view bytes,
        Ant::IO::AtomicPathRole requestedRole,
        std::string_view replacement)
    {
        const std::uint32_t oldPayloadLength = ReadLittleUint32(bytes, 12);
        const std::size_t payloadEnd = 16u + oldPayloadLength;
        const std::size_t roleCountOffset = AtomicRecordRoleCountOffset(bytes);
        const std::uint32_t roleCount = ReadLittleUint32(bytes, roleCountOffset);
        std::size_t cursor = roleCountOffset + 4u;
        std::size_t pathLengthOffset = std::string_view::npos;
        std::size_t oldPathEnd = 0;
        for (std::uint32_t index = 0; index < roleCount; ++index)
        {
            REQUIRE(cursor < payloadEnd);
            const auto role = static_cast<Ant::IO::AtomicPathRole>(
                static_cast<std::uint8_t>(bytes[cursor++]));
            REQUIRE(payloadEnd - cursor >= 4u);
            const std::uint32_t pathLength = ReadLittleUint32(bytes, cursor);
            const std::size_t candidateLengthOffset = cursor;
            cursor += 4u;
            REQUIRE(pathLength <= payloadEnd - cursor);
            const std::size_t candidateEnd = cursor + pathLength;
            if (role == requestedRole)
            {
                pathLengthOffset = candidateLengthOffset;
                oldPathEnd = candidateEnd;
                break;
            }
            cursor = candidateEnd;
        }
        REQUIRE(pathLengthOffset != std::string_view::npos);
        REQUIRE(replacement.size() <= std::numeric_limits<std::uint32_t>::max());

        std::string result(bytes.substr(0, pathLengthOffset));
        AppendLittleUint32(result, static_cast<std::uint32_t>(replacement.size()));
        result.append(replacement);
        result.append(bytes.substr(oldPathEnd, payloadEnd - oldPathEnd));
        WriteLittleUint32(
            result,
            12,
            static_cast<std::uint32_t>(result.size() - 16u));
        RechecksumAtomicRecordHeader(result);
        return result;
    }

    std::size_t CountDirectoryEntries(const std::filesystem::path& path)
    {
        return static_cast<std::size_t>(
            std::distance(
                std::filesystem::directory_iterator(path),
                std::filesystem::directory_iterator()));
    }

#if defined(_WIN32)
    Ant::IO::FileIdentity ReadNativeFileIdentity(const std::filesystem::path& path)
    {
        const HANDLE handle = ::CreateFileW(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        REQUIRE(handle != INVALID_HANDLE_VALUE);
        FILE_ID_INFO native{};
        REQUIRE(::GetFileInformationByHandleEx(handle, FileIdInfo, &native, sizeof(native)) != 0);
        REQUIRE(::CloseHandle(handle) != 0);

        Ant::IO::FileIdentity identity;
        for (std::size_t index = 0; index < 8; ++index)
        {
            identity.m_Volume.m_Value[index] =
                static_cast<std::uint8_t>(native.VolumeSerialNumber >> (index * 8u));
        }
        std::copy_n(
            native.FileId.Identifier,
            identity.m_Value.size(),
            identity.m_Value.begin());
        return identity;
    }

    class ScopedNativeHandle final
    {
    public:
        ScopedNativeHandle() noexcept = default;
        explicit ScopedNativeHandle(HANDLE handle) noexcept : m_Handle(handle) {}
        ScopedNativeHandle(const ScopedNativeHandle&) = delete;
        ScopedNativeHandle& operator=(const ScopedNativeHandle&) = delete;
        ScopedNativeHandle(ScopedNativeHandle&& other) noexcept
            : m_Handle(std::exchange(other.m_Handle, INVALID_HANDLE_VALUE))
        {
        }
        ScopedNativeHandle& operator=(ScopedNativeHandle&& other) noexcept
        {
            if (this != &other)
            {
                Reset();
                m_Handle = std::exchange(other.m_Handle, INVALID_HANDLE_VALUE);
            }
            return *this;
        }
        ~ScopedNativeHandle() { Reset(); }
        [[nodiscard]] HANDLE Get() const noexcept { return m_Handle; }
        [[nodiscard]] bool IsValid() const noexcept
        {
            return m_Handle != INVALID_HANDLE_VALUE && m_Handle != nullptr;
        }
        HANDLE Release() noexcept
        {
            return std::exchange(m_Handle, INVALID_HANDLE_VALUE);
        }
        void Reset(HANDLE handle = INVALID_HANDLE_VALUE) noexcept
        {
            if (IsValid())
            {
                (void)::CloseHandle(m_Handle);
            }
            m_Handle = handle;
        }

    private:
        HANDLE m_Handle = INVALID_HANDLE_VALUE;
    };

    DWORD CreateDirectoryJunction(
        const std::filesystem::path& junction,
        const std::filesystem::path& target) noexcept
    {
        if (::CreateDirectoryW(junction.c_str(), nullptr) == 0)
        {
            return ::GetLastError();
        }
        ScopedNativeHandle junctionHandle(::CreateFileW(
            junction.c_str(),
            GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr));
        if (!junctionHandle.IsValid())
        {
            const DWORD nativeError = ::GetLastError();
            (void)::RemoveDirectoryW(junction.c_str());
            return nativeError;
        }

        struct MountPointReparseData final
        {
            DWORD m_Tag = IO_REPARSE_TAG_MOUNT_POINT;
            WORD m_DataLength = 0;
            WORD m_Reserved = 0;
            WORD m_SubstituteOffset = 0;
            WORD m_SubstituteLength = 0;
            WORD m_PrintOffset = 0;
            WORD m_PrintLength = 0;
            wchar_t m_PathBuffer[1]{};
        };
        const std::wstring printName = target.native();
        const std::wstring substituteName = L"\\??\\" + printName;
        const std::size_t substituteBytes = substituteName.size() * sizeof(wchar_t);
        const std::size_t printBytes = printName.size() * sizeof(wchar_t);
        const std::size_t pathBytes = substituteBytes + sizeof(wchar_t) +
            printBytes + sizeof(wchar_t);
        const std::size_t reparseDataLength = sizeof(WORD) * 4u + pathBytes;
        const std::size_t totalBytes = offsetof(MountPointReparseData, m_PathBuffer) +
            pathBytes;
        if (reparseDataLength > std::numeric_limits<WORD>::max() ||
            totalBytes > std::numeric_limits<DWORD>::max())
        {
            (void)::RemoveDirectoryW(junction.c_str());
            return ERROR_INSUFFICIENT_BUFFER;
        }

        std::vector<std::byte> storage(totalBytes);
        auto* reparse = reinterpret_cast<MountPointReparseData*>(storage.data());
        reparse->m_Tag = IO_REPARSE_TAG_MOUNT_POINT;
        reparse->m_DataLength = static_cast<WORD>(reparseDataLength);
        reparse->m_SubstituteOffset = 0;
        reparse->m_SubstituteLength = static_cast<WORD>(substituteBytes);
        reparse->m_PrintOffset =
            static_cast<WORD>(substituteBytes + sizeof(wchar_t));
        reparse->m_PrintLength = static_cast<WORD>(printBytes);
        std::memcpy(reparse->m_PathBuffer, substituteName.data(), substituteBytes);
        std::memcpy(
            reinterpret_cast<std::byte*>(reparse->m_PathBuffer) +
                reparse->m_PrintOffset,
            printName.data(),
            printBytes);
        DWORD returned = 0;
        if (::DeviceIoControl(
                junctionHandle.Get(),
                FSCTL_SET_REPARSE_POINT,
                reparse,
                static_cast<DWORD>(totalBytes),
                nullptr,
                0,
                &returned,
                nullptr) == 0)
        {
            const DWORD nativeError = ::GetLastError();
            (void)::RemoveDirectoryW(junction.c_str());
            return nativeError;
        }
        return ERROR_SUCCESS;
    }

    std::filesystem::path GetSceneDocumentStorageHelperPath()
    {
        std::wstring executable(32'768, L'\0');
        const DWORD length = ::GetModuleFileNameW(
            nullptr,
            executable.data(),
            static_cast<DWORD>(executable.size()));
        REQUIRE(length != 0);
        REQUIRE(length < executable.size());
        executable.resize(length);
        return std::filesystem::path(executable).parent_path() /
            "SceneDocumentStorageHelper.exe";
    }

    std::wstring QuoteWindowsArgument(std::wstring_view argument)
    {
        std::wstring quoted;
        quoted.push_back(L'\"');
        std::size_t slashCount = 0;
        for (const wchar_t character : argument)
        {
            if (character == L'\\')
            {
                ++slashCount;
                continue;
            }
            if (character == L'\"')
            {
                quoted.append(slashCount * 2u + 1u, L'\\');
                quoted.push_back(L'\"');
            }
            else
            {
                quoted.append(slashCount, L'\\');
                quoted.push_back(character);
            }
            slashCount = 0;
        }
        quoted.append(slashCount * 2u, L'\\');
        quoted.push_back(L'\"');
        return quoted;
    }

    class HelperChildProcess final
    {
    public:
        static HelperChildProcess Start(std::span<const std::wstring> arguments)
        {
            SECURITY_ATTRIBUTES security{};
            security.nLength = sizeof(security);
            security.bInheritHandle = TRUE;
            HANDLE readPipe = INVALID_HANDLE_VALUE;
            HANDLE writePipe = INVALID_HANDLE_VALUE;
            REQUIRE(::CreatePipe(&readPipe, &writePipe, &security, 0) != 0);
            ScopedNativeHandle ownedRead(readPipe);
            ScopedNativeHandle ownedWrite(writePipe);
            REQUIRE(::SetHandleInformation(
                        ownedRead.Get(),
                        HANDLE_FLAG_INHERIT,
                        0) != 0);

            const std::filesystem::path helperPath =
                GetSceneDocumentStorageHelperPath();
            REQUIRE(std::filesystem::exists(helperPath));
            std::wstring commandLine = QuoteWindowsArgument(helperPath.native());
            for (const std::wstring& argument : arguments)
            {
                commandLine.push_back(L' ');
                commandLine += QuoteWindowsArgument(argument);
            }
            commandLine.push_back(L'\0');

            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
            startup.hStdOutput = ownedWrite.Get();
            startup.hStdError = ownedWrite.Get();
            PROCESS_INFORMATION process{};
            REQUIRE(::CreateProcessW(
                        helperPath.c_str(),
                        commandLine.data(),
                        nullptr,
                        nullptr,
                        TRUE,
                        CREATE_NO_WINDOW,
                        nullptr,
                        nullptr,
                        &startup,
                        &process) != 0);
            ownedWrite.Reset();
            ScopedNativeHandle thread(process.hThread);
            HelperChildProcess child;
            child.m_Process.Reset(process.hProcess);
            child.m_Output = std::move(ownedRead);
            return child;
        }

        HelperChildProcess() noexcept = default;
        HelperChildProcess(const HelperChildProcess&) = delete;
        HelperChildProcess& operator=(const HelperChildProcess&) = delete;
        HelperChildProcess(HelperChildProcess&&) noexcept = default;
        HelperChildProcess& operator=(HelperChildProcess&&) noexcept = default;

        bool Wait(DWORD timeoutMilliseconds = 30'000) noexcept
        {
            return m_Process.IsValid() &&
                ::WaitForSingleObject(m_Process.Get(), timeoutMilliseconds) == WAIT_OBJECT_0;
        }

        bool Terminate() noexcept
        {
            if (!m_Process.IsValid() ||
                ::TerminateProcess(m_Process.Get(), 197u) == 0)
            {
                return false;
            }
            return ::WaitForSingleObject(m_Process.Get(), 10'000) == WAIT_OBJECT_0;
        }

        [[nodiscard]] DWORD GetExitCode() const noexcept
        {
            DWORD exitCode = STILL_ACTIVE;
            if (m_Process.IsValid())
            {
                (void)::GetExitCodeProcess(m_Process.Get(), &exitCode);
            }
            return exitCode;
        }

        std::string ReadOutput()
        {
            std::string output;
            std::array<char, 4096> buffer{};
            for (;;)
            {
                DWORD read = 0;
                if (::ReadFile(
                        m_Output.Get(),
                        buffer.data(),
                        static_cast<DWORD>(buffer.size()),
                        &read,
                        nullptr) == 0 || read == 0)
                {
                    break;
                }
                output.append(buffer.data(), read);
            }
            return output;
        }

    private:
        ScopedNativeHandle m_Process;
        ScopedNativeHandle m_Output;
    };

    struct HelperRunResult final
    {
        DWORD m_ExitCode = STILL_ACTIVE;
        std::string m_Output;
    };

    HelperRunResult RunStorageHelper(std::initializer_list<std::wstring> arguments)
    {
        const std::vector<std::wstring> owned(arguments);
        HelperChildProcess child = HelperChildProcess::Start(owned);
        REQUIRE(child.Wait());
        return HelperRunResult{
            .m_ExitCode = child.GetExitCode(),
            .m_Output = child.ReadOutput(),
        };
    }

    bool WaitForMarker(
        const std::filesystem::path& marker,
        DWORD timeoutMilliseconds = 15'000) noexcept
    {
        const ULONGLONG start = ::GetTickCount64();
        while (::GetTickCount64() - start < timeoutMilliseconds)
        {
            if (::GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES)
            {
                return true;
            }
            ::Sleep(5);
        }
        return false;
    }

    std::vector<std::filesystem::path> FindPathsContaining(
        const std::filesystem::path& directory,
        std::wstring_view marker)
    {
        std::vector<std::filesystem::path> matches;
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(directory))
        {
            if (entry.path().filename().native().find(marker) != std::wstring::npos)
            {
                matches.push_back(entry.path());
            }
        }
        return matches;
    }

    enum class CleanupMutation : std::uint8_t
    {
        RemoveBackupPath,
        SubstituteBackupPath,
        MakeBackupReadOnly,
        ReplaceBackupPathWithReparsePoint,
    };

    struct CleanupMutationContext final
    {
        CleanupMutation m_Mutation = CleanupMutation::RemoveBackupPath;
        std::filesystem::path m_BackupPath;
        std::filesystem::path m_PreservedPath;
        bool m_bTriggered = false;
        DWORD m_NativeError = ERROR_SUCCESS;
    };

    void MutateCleanupEvidence(
        void* rawContext,
        Ant::IO::AtomicFilePhase phase) noexcept
    {
        auto& context = *static_cast<CleanupMutationContext*>(rawContext);
        const Ant::IO::AtomicFilePhase mutationPhase =
            context.m_Mutation == CleanupMutation::MakeBackupReadOnly
            ? Ant::IO::AtomicFilePhase::Cleanup
            : Ant::IO::AtomicFilePhase::NamespaceReplace;
        if (phase != mutationPhase || context.m_bTriggered)
        {
            return;
        }
        context.m_bTriggered = true;
        if (context.m_Mutation == CleanupMutation::MakeBackupReadOnly)
        {
            if (::SetFileAttributesW(
                    context.m_BackupPath.c_str(),
                    FILE_ATTRIBUTE_READONLY) == 0)
            {
                context.m_NativeError = ::GetLastError();
            }
            return;
        }
        if (::MoveFileExW(
                context.m_BackupPath.c_str(),
                context.m_PreservedPath.c_str(),
                0) == 0)
        {
            context.m_NativeError = ::GetLastError();
            return;
        }
        if (context.m_Mutation == CleanupMutation::ReplaceBackupPathWithReparsePoint)
        {
            constexpr DWORD AllowUnprivilegedCreate = 0x2u;
            if (::CreateSymbolicLinkW(
                    context.m_BackupPath.c_str(),
                    context.m_PreservedPath.c_str(),
                    AllowUnprivilegedCreate) == 0)
            {
                context.m_NativeError = ::GetLastError();
            }
            return;
        }
        if (context.m_Mutation != CleanupMutation::SubstituteBackupPath)
        {
            return;
        }
        ScopedNativeHandle substitute(::CreateFileW(
            context.m_BackupPath.c_str(),
            GENERIC_WRITE,
            0,
            nullptr,
            CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL,
            nullptr));
        if (!substitute.IsValid())
        {
            context.m_NativeError = ::GetLastError();
            return;
        }
        constexpr std::string_view ForeignBytes = "foreign-backup-substitute";
        DWORD written = 0;
        if (::WriteFile(
                substitute.Get(),
                ForeignBytes.data(),
                static_cast<DWORD>(ForeignBytes.size()),
                &written,
                nullptr) == 0 || written != ForeignBytes.size() ||
            ::FlushFileBuffers(substitute.Get()) == 0)
        {
            context.m_NativeError = ::GetLastError();
        }
    }

    Ant::IO::AtomicFileResult ReconcileRecordWithFault(
        const std::filesystem::path& recordPath,
        Ant::IO::AtomicFileTestFault fault)
    {
        AuthorizationCapture recordCapture;
        Ant::IO::AtomicPathAuthorizationResult authorizedRecord = AuthorizeTestPath(
            recordPath,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            recordCapture,
            fault);
        REQUIRE(authorizedRecord.HasValue());

        Ant::IO::AtomicRecordInspectionResult inspected =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(authorizedRecord.GetValue()));
        REQUIRE(inspected.HasValue());
        const Ant::IO::AtomicFileEvidence evidence = inspected.GetValue().GetEvidence();

        const std::array<std::pair<Ant::IO::AtomicPathRole, std::filesystem::path>, 3>
            rolePaths = {{
                {Ant::IO::AtomicPathRole::Target, evidence.m_TargetPath},
                {Ant::IO::AtomicPathRole::Candidate, evidence.m_CandidatePath},
                {Ant::IO::AtomicPathRole::Backup, evidence.m_BackupPath},
            }};
        std::array<AuthorizationCapture, rolePaths.size()> roleCaptures;
        std::vector<Ant::IO::AuthorizedAtomicPath> roles;
        roles.reserve(rolePaths.size());
        for (std::size_t index = 0; index < rolePaths.size(); ++index)
        {
            const auto& [role, path] = rolePaths[index];
            const Ant::IO::AtomicPathExpectedState expectedState =
                std::filesystem::exists(path)
                ? Ant::IO::AtomicPathExpectedState::ExistingRegularFile
                : Ant::IO::AtomicPathExpectedState::AbsentLeaf;
            Ant::IO::AtomicPathAuthorizationResult authorizedRole = AuthorizeTestPath(
                path,
                role,
                expectedState,
                Ant::IO::AtomicPathPurpose::ReconcileParticipant,
                roleCaptures[index]);
            REQUIRE(authorizedRole.HasValue());
            roles.emplace_back(std::move(authorizedRole.GetValue()));
        }

        Ant::IO::AtomicReconcileAuthorizationResult bound =
            Ant::IO::AtomicFileWriter::BindAuthorizedReconcile(
                std::move(inspected.GetValue()),
                std::move(roles));
        REQUIRE(bound.HasValue());
        return Ant::IO::AtomicFileWriter::ReconcileAuthorized(
            std::move(bound.GetValue()));
    }

    Ant::IO::AtomicRecordInspectionResult InspectProjectionRecordWithFault(
        ScopedAtomicFileDirectory& directory,
        std::string_view stem,
        Ant::IO::AtomicFileTestFault fault)
    {
        const std::string ownedStem(stem);
        const std::filesystem::path target =
            directory.GetPath() / (ownedStem + ".scene");
        WriteWholeFile(target, "baseline");
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        Ant::IO::AtomicFilePrepareResult preparedResult =
            Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE(preparedResult.HasValue());
        Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());

        const std::filesystem::path recordPath =
            directory.GetPath() / (ownedStem + ".record");
        WriteWholeFile(recordPath, ReadWholeFile(prepared.GetEvidence().m_RecordPath));
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            recordPath,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            capture,
            fault);
        REQUIRE(authorized.HasValue());
        return Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    }
#endif
}

TEST_CASE("Atomic file API exposes explicit tri-state portable values", "[Core][IO][AtomicFileWriter]")
{
    using namespace Ant::IO;

    STATIC_REQUIRE(std::is_enum_v<AtomicFileOutcome>);
    STATIC_REQUIRE(std::is_enum_v<AtomicFileError>);
    STATIC_REQUIRE(std::is_enum_v<AtomicFilePhase>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<PreparedAtomicFile>);
    STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<PreparedAtomicFile>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<PreparedAtomicFile>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<PreparedAtomicFile>);

    CHECK(AtomicFileOutcome::NotCommitted != AtomicFileOutcome::Committed);
    CHECK(AtomicFileOutcome::Committed != AtomicFileOutcome::Indeterminate);
    CHECK(AtomicFileError::UnsupportedAtomicReplace != AtomicFileError::None);
    CHECK(AtomicFilePhase::NamespaceReplace != AtomicFilePhase::Reconcile);
}

TEST_CASE("Atomic file authorization and removal capabilities are opaque move-only values", "[Core][IO][AtomicFileWriter][Authorization]")
{
    using namespace Ant::IO;

    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<AuthorizedAtomicPath>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<InspectedAtomicRecordManifest>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<AuthorizedAtomicReconcile>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<ExactObjectRemovalCapability>);
    STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<ExactObjectRemovalCapability>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<AuthorizedAtomicPath>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<InspectedAtomicRecordManifest>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<AuthorizedAtomicReconcile>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<ExactObjectRemovalCapability>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<ExactObjectRemovalCapability>);
    STATIC_REQUIRE(std::is_copy_constructible_v<AtomicRecordManifestProjection>);
    STATIC_REQUIRE(std::is_copy_assignable_v<AtomicRecordManifestProjection>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<AtomicRecordManifestProjection>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<AtomicRecordManifestProjection>);
    STATIC_REQUIRE(noexcept(std::declval<ExactObjectRemovalCapability&>().Execute()));
    STATIC_REQUIRE(noexcept(std::declval<AuthorizedAtomicPath&>().Reset()));
    STATIC_REQUIRE(noexcept(std::declval<InspectedAtomicRecordManifest&>().Reset()));

    using CommitReturn = decltype(
        AtomicFileWriter::Commit(std::declval<PreparedAtomicFile&&>()));
    using WriteReturn = decltype(
        AtomicFileWriter::Write(std::declval<const AtomicFileRequest&>()));
    STATIC_REQUIRE(std::is_same_v<CommitReturn, AtomicFileCommitResult>);
    STATIC_REQUIRE(std::is_same_v<WriteReturn, AtomicFileCommitResult>);

    CHECK(AtomicFileError::RecordLimitsExceeded != AtomicFileError::CorruptRecoveryRecord);
    CHECK(AtomicFileError::ResourceExhausted != AtomicFileError::RecordLimitsExceeded);
    CHECK(AtomicPathRole::Record != AtomicPathRole::Target);
    CHECK(AtomicPathExpectedState::ExistingRegularFile !=
          AtomicPathExpectedState::AbsentLeaf);
    CHECK(AtomicPathPurpose::RecordInspectionAndReconcile !=
          AtomicPathPurpose::ExactObjectRemoval);
    CHECK(AtomicRecordMaxBytes == 512u * 1024u);
    CHECK(AtomicRecordMaxCompleteFrames == 64u);
    CHECK(AtomicRecordMaxRoles == 4u);
    CHECK(AtomicRecordMaxPathUtf8Bytes == 64u * 1024u);
    CHECK(AtomicRecordMaxProjectionPathBytes == 256u * 1024u);
}

TEST_CASE("Atomic public requests reject invalid enum values before authorization or storage access", "[Core][IO][AtomicFileWriter][Authorization]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path existing = directory.GetPath() / "Existing.scene";
    const std::filesystem::path absent = directory.GetPath() / "Absent.scene";
    WriteWholeFile(existing, "baseline");

    SECTION("invalid role")
    {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationRequest request;
        request.m_Path = existing;
        request.m_Role = static_cast<Ant::IO::AtomicPathRole>(0xffu);
        request.m_ExpectedState = Ant::IO::AtomicPathExpectedState::ExistingRegularFile;
        request.m_Purpose = Ant::IO::AtomicPathPurpose::ExactObjectRemoval;
        request.m_Context = &capture;
        request.m_Authorize = &CaptureAuthorization;
        Ant::IO::AtomicPathAuthorizationResult result =
            Ant::IO::AtomicFileWriter::AuthorizePath(request);
        CHECK_FALSE(result.HasValue());
        CHECK(capture.m_CallCount == 0);
    }
    SECTION("invalid expected state")
    {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationRequest request;
        request.m_Path = absent;
        request.m_Role = Ant::IO::AtomicPathRole::Target;
        request.m_ExpectedState =
            static_cast<Ant::IO::AtomicPathExpectedState>(0xffu);
        request.m_Purpose = Ant::IO::AtomicPathPurpose::ReconcileParticipant;
        request.m_Context = &capture;
        request.m_Authorize = &CaptureAuthorization;
        Ant::IO::AtomicPathAuthorizationResult result =
            Ant::IO::AtomicFileWriter::AuthorizePath(request);
        CHECK_FALSE(result.HasValue());
        CHECK(capture.m_CallCount == 0);
    }
    SECTION("invalid purpose")
    {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationRequest request;
        request.m_Path = existing;
        request.m_Role = Ant::IO::AtomicPathRole::Target;
        request.m_ExpectedState = Ant::IO::AtomicPathExpectedState::ExistingRegularFile;
        request.m_Purpose = static_cast<Ant::IO::AtomicPathPurpose>(0xffu);
        request.m_Context = &capture;
        request.m_Authorize = &CaptureAuthorization;
        Ant::IO::AtomicPathAuthorizationResult result =
            Ant::IO::AtomicFileWriter::AuthorizePath(request);
        CHECK_FALSE(result.HasValue());
        CHECK(capture.m_CallCount == 0);
    }
    SECTION("invalid operation")
    {
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = existing;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = static_cast<Ant::IO::AtomicFileOperation>(0xffu);
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        Ant::IO::AtomicFilePrepareResult result =
            Ant::IO::AtomicFileWriter::Prepare(request);
        CHECK_FALSE(result.HasValue());
        if (!result.HasValue())
        {
            CHECK(result.GetError().m_Phase == Ant::IO::AtomicFilePhase::ProbeBackend);
        }
        CHECK(ReadWholeFile(existing) == "baseline");
        CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
    }
}

TEST_CASE("Atomic file fingerprints use known SHA-256 vectors", "[Core][IO][AtomicFileWriter]")
{
    const Ant::IO::ContentFingerprint empty =
        Ant::IO::AtomicFileWriter::ComputeFingerprint("");
    CHECK(empty.m_ByteCount == 0);
    CHECK(empty.IsValid());
    CHECK(empty.ToHexString() ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    const Ant::IO::ContentFingerprint abc =
        Ant::IO::AtomicFileWriter::ComputeFingerprint("abc");
    CHECK(abc.m_ByteCount == 3);
    CHECK(abc.IsValid());
    CHECK(abc.ToHexString() ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(abc == Ant::IO::AtomicFileWriter::ComputeFingerprint("abc"));
    CHECK_FALSE(abc == Ant::IO::AtomicFileWriter::ComputeFingerprint("abd"));
    CHECK_FALSE(Ant::IO::ContentFingerprint{}.IsValid());
}

TEST_CASE("Atomic path authorization retains the exact Core-opened object across policy approval", "[Core][IO][AtomicFileWriter][Authorization]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Authorized.scene";
    const std::filesystem::path renamed = directory.GetPath() / "Renamed.scene";
    WriteWholeFile(target, "authorized-bytes");

    AuthorizationCapture rejected;
    rejected.m_bAccept = false;
    Ant::IO::AtomicPathAuthorizationResult rejectedResult = AuthorizeTestPath(
        target,
        Ant::IO::AtomicPathRole::Target,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
        rejected);
    REQUIRE_FALSE(rejectedResult.HasValue());
    CHECK(rejected.m_CallCount == 1);
    CHECK(rejectedResult.GetError().m_Error == Ant::IO::AtomicFileError::Conflict);

    AuthorizationCapture accepted;
    Ant::IO::AtomicPathAuthorizationResult authorizedResult = AuthorizeTestPath(
        target,
        Ant::IO::AtomicPathRole::Target,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
        accepted);
    REQUIRE(authorizedResult.HasValue());
    Ant::IO::AuthorizedAtomicPath authorized =
        std::move(authorizedResult.GetValue());
    CHECK(accepted.m_CallCount == 1);
    CHECK(authorized.IsValid());
    CHECK(authorized.GetView().m_File.IsValid());
    CHECK(authorized.GetView().m_CanonicalPath == std::filesystem::weakly_canonical(target));
#if defined(_WIN32)
    HANDLE writer = ::CreateFileW(
        target.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    CHECK(writer == INVALID_HANDLE_VALUE);
    CHECK(::GetLastError() == ERROR_SHARING_VIOLATION);
    CHECK(::MoveFileExW(target.c_str(), renamed.c_str(), 0) == 0);
    CHECK(::GetLastError() == ERROR_SHARING_VIOLATION);
    CHECK(::DeleteFileW(target.c_str()) == 0);
    CHECK(::GetLastError() == ERROR_SHARING_VIOLATION);
#endif
    authorized = Ant::IO::AuthorizedAtomicPath{};
    std::error_code renameError;
    std::filesystem::rename(target, renamed, renameError);
    CHECK_FALSE(renameError);
    CHECK(ReadWholeFile(renamed) == "authorized-bytes");
}

#if defined(_WIN32)
TEST_CASE("Atomic exact-object removal is explicit move-only and caches one same-handle result", "[Core][IO][AtomicFileWriter][Authorization]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Rollback.scene";
    WriteWholeFile(target, "rollback-bytes");
    const Ant::IO::FileIdentity identity = ReadNativeFileIdentity(target);
    const Ant::IO::ContentFingerprint content =
        Ant::IO::AtomicFileWriter::ComputeFingerprint("rollback-bytes");
    const Ant::Guid operationId = Ant::Guid::NewGuid();

    SECTION("wrong journal evidence never arms or deletes")
    {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            target,
            Ant::IO::AtomicPathRole::Target,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
            capture);
        REQUIRE(authorized.HasValue());
        Ant::IO::ExactObjectRemovalPrepareResult removal =
            Ant::IO::AtomicFileWriter::PrepareExactObjectRemoval(
                std::move(authorized.GetValue()),
                operationId,
                identity,
                Ant::IO::AtomicFileWriter::ComputeFingerprint("wrong"));
        REQUIRE_FALSE(removal.HasValue());
        CHECK(std::filesystem::exists(target));
        CHECK(ReadWholeFile(target) == "rollback-bytes");
    }

    SECTION("destruction is inert")
    {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            target,
            Ant::IO::AtomicPathRole::Target,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
            capture);
        REQUIRE(authorized.HasValue());
        {
            Ant::IO::ExactObjectRemovalPrepareResult removal =
                Ant::IO::AtomicFileWriter::PrepareExactObjectRemoval(
                    std::move(authorized.GetValue()),
                    operationId,
                    identity,
                    content);
            REQUIRE(removal.HasValue());
            CHECK(removal.GetValue().IsValid());
        }
        CHECK(std::filesystem::exists(target));
        CHECK(ReadWholeFile(target) == "rollback-bytes");
    }

    SECTION("move transfers one-shot execution")
    {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            target,
            Ant::IO::AtomicPathRole::Target,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
            capture);
        REQUIRE(authorized.HasValue());
        Ant::IO::ExactObjectRemovalPrepareResult prepared =
            Ant::IO::AtomicFileWriter::PrepareExactObjectRemoval(
                std::move(authorized.GetValue()),
                operationId,
                identity,
                content);
        REQUIRE(prepared.HasValue());
        Ant::IO::ExactObjectRemovalCapability original =
            std::move(prepared.GetValue());
        Ant::IO::ExactObjectRemovalCapability moved = std::move(original);
        CHECK_FALSE(original.IsValid());
        CHECK(moved.IsValid());
        const Ant::IO::AtomicFileResult* first = &moved.Execute();
        CHECK(first->m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
        CHECK_FALSE(std::filesystem::exists(target));
        const Ant::IO::AtomicFileResult* second = &moved.Execute();
        CHECK(second == first);
        CHECK(second->m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
        CHECK(original.Execute().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    }

    SECTION("checked disposition and close failures are cached and preserve the object")
    {
        const std::array faults = {
            Ant::IO::AtomicFileTestFault::ExactRemovalDispositionFailure,
            Ant::IO::AtomicFileTestFault::ExactRemovalCloseFailure,
        };
        for (const Ant::IO::AtomicFileTestFault fault : faults)
        {
            CAPTURE(static_cast<int>(fault));
            AuthorizationCapture capture;
            Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
                target,
                Ant::IO::AtomicPathRole::Target,
                Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
                Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
                capture,
                fault);
            REQUIRE(authorized.HasValue());
            Ant::IO::ExactObjectRemovalPrepareResult prepared =
                Ant::IO::AtomicFileWriter::PrepareExactObjectRemoval(
                    std::move(authorized.GetValue()),
                    operationId,
                    identity,
                    content);
            REQUIRE(prepared.HasValue());
            const Ant::IO::AtomicFileResult* first = &prepared.GetValue().Execute();
            CHECK(first->m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
            CHECK(first->m_Error == Ant::IO::AtomicFileError::IoFailure);
            CHECK(first->m_NativeError != 0);
            CHECK(ReadWholeFile(target) == "rollback-bytes");
            const Ant::IO::AtomicFileResult* second = &prepared.GetValue().Execute();
            CHECK(second == first);
            CHECK(ReadWholeFile(target) == "rollback-bytes");
        }
    }

    SECTION("POSIX disposition removes the exact namespace link while a compatible reader survives")
    {
        ScopedNativeHandle reader(::CreateFileW(
            target.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr));
        REQUIRE(reader.IsValid());
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            target,
            Ant::IO::AtomicPathRole::Target,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
            capture);
        REQUIRE(authorized.HasValue());
        Ant::IO::ExactObjectRemovalPrepareResult prepared =
            Ant::IO::AtomicFileWriter::PrepareExactObjectRemoval(
                std::move(authorized.GetValue()),
                operationId,
                identity,
                content);
        REQUIRE(prepared.HasValue());
        const Ant::IO::AtomicFileResult& removed = prepared.GetValue().Execute();
        CHECK(removed.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
        CHECK_FALSE(std::filesystem::exists(target));

        LARGE_INTEGER zero{};
        REQUIRE(::SetFilePointerEx(reader.Get(), zero, nullptr, FILE_BEGIN) != 0);
        std::array<char, 32> bytes{};
        DWORD read = 0;
        REQUIRE(::ReadFile(
                    reader.Get(),
                    bytes.data(),
                    static_cast<DWORD>(bytes.size()),
                    &read,
                    nullptr) != 0);
        CHECK(std::string_view(bytes.data(), read) == "rollback-bytes");
    }
}

#if defined(_WIN32)
TEST_CASE("Atomic exact-object removal caches native delete failure without touching a substitute", "[Core][IO][AtomicFileWriter][Authorization][Cleanup]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "ReadOnlyRemoval.scene";
    WriteWholeFile(target, "read-only-removal");
    const Ant::IO::FileIdentity identity = ReadNativeFileIdentity(target);
    const Ant::IO::ContentFingerprint content =
        Ant::IO::AtomicFileWriter::ComputeFingerprint("read-only-removal");
    REQUIRE(::SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_READONLY) != 0);

    {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            target,
            Ant::IO::AtomicPathRole::Target,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
            capture);
        REQUIRE(authorized.HasValue());
        Ant::IO::ExactObjectRemovalPrepareResult prepared =
            Ant::IO::AtomicFileWriter::PrepareExactObjectRemoval(
                std::move(authorized.GetValue()),
                Ant::Guid::NewGuid(),
                identity,
                content);
        REQUIRE(prepared.HasValue());
        Ant::IO::ExactObjectRemovalCapability capability =
            std::move(prepared.GetValue());
        const Ant::IO::AtomicFileResult& first = capability.Execute();
        CHECK(first.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(first.m_Error == Ant::IO::AtomicFileError::IoFailure);
        CHECK(first.m_Phase == Ant::IO::AtomicFilePhase::Cleanup);
        CHECK(first.m_NativeError != 0);
        REQUIRE(std::filesystem::exists(target));
        CHECK(ReadNativeFileIdentity(target) == identity);
        CHECK(ReadWholeFile(target) == "read-only-removal");
        const Ant::IO::AtomicFileResult& second = capability.Execute();
        CHECK(std::addressof(second) == std::addressof(first));
        CHECK(second.m_NativeError == first.m_NativeError);
        CHECK(ReadNativeFileIdentity(target) == identity);
    }
    REQUIRE(::SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL) != 0);
    REQUIRE(::DeleteFileW(target.c_str()) != 0);
}
#endif
#endif

TEST_CASE("Atomic file preparation persists validated evidence without publishing the target", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "NewScene.antmeta";
    const std::string content("candidate\0bytes", 15);
    bool bValidatorObservedExactClosedBytes = false;

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = content;
    request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
    request.m_Validator = [&](std::string_view observed) {
        bValidatorObservedExactClosedBytes = observed == content;
        return bValidatorObservedExactClosedBytes
            ? Ant::Status::Success()
            : Ant::Status::Failure("candidate bytes changed");
    };

    std::filesystem::path candidate;
    std::filesystem::path record;
    {
        Ant::IO::AtomicFilePrepareResult preparedResult =
            Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE(preparedResult.HasValue());
        Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());
        REQUIRE(prepared.IsValid());
        CHECK(bValidatorObservedExactClosedBytes);

        const Ant::IO::AtomicFileEvidence& evidence = prepared.GetEvidence();
        candidate = evidence.m_CandidatePath;
        record = evidence.m_RecordPath;
        CHECK(evidence.m_OperationId.IsZero() == false);
        CHECK(evidence.m_BackendName == "WindowsLocalFixedNTFS");
        CHECK(evidence.m_TargetPath == std::filesystem::weakly_canonical(target));
        CHECK(evidence.m_Candidate.m_Content ==
              Ant::IO::AtomicFileWriter::ComputeFingerprint(content));
        CHECK(evidence.m_Candidate.m_File.IsValid());
        CHECK(evidence.m_Candidate.m_Volume.IsValid());
        CHECK(std::filesystem::exists(candidate));
        CHECK(std::filesystem::exists(record));
        CHECK_FALSE(std::filesystem::exists(target));
        CHECK(ReadWholeFile(candidate) == content);
    }

    CHECK_FALSE(std::filesystem::exists(target));
    CHECK_FALSE(std::filesystem::exists(candidate));
    CHECK_FALSE(std::filesystem::exists(record));
}

TEST_CASE("Atomic file preparation faults preserve the authoritative baseline", "[Core][IO][AtomicFileWriter]")
{
    using Ant::IO::AtomicFilePhase;
    using Ant::IO::AtomicFileTestFault;
    struct FaultCase final
    {
        AtomicFileTestFault m_Fault;
        AtomicFilePhase m_Phase;
    };
    const std::vector<FaultCase> cases = {
        {AtomicFileTestFault::CreateCandidate, AtomicFilePhase::CreateCandidate},
        {AtomicFileTestFault::ShortWrite, AtomicFilePhase::WriteCandidate},
        {AtomicFileTestFault::ZeroWrite, AtomicFilePhase::WriteCandidate},
        {AtomicFileTestFault::FlushCandidate, AtomicFilePhase::FlushCandidate},
        {AtomicFileTestFault::CloseCandidate, AtomicFilePhase::CloseCandidate},
        {AtomicFileTestFault::ReopenCandidate, AtomicFilePhase::ReadBackCandidate},
        {AtomicFileTestFault::ShortRead, AtomicFilePhase::ReadBackCandidate},
        {AtomicFileTestFault::LongRead, AtomicFilePhase::ReadBackCandidate},
        {AtomicFileTestFault::ChangedDuringRead, AtomicFilePhase::ReadBackCandidate},
        {AtomicFileTestFault::FingerprintCandidate, AtomicFilePhase::ReadBackCandidate},
        {AtomicFileTestFault::CreateRecord, AtomicFilePhase::PersistPreReplaceRecord},
        {AtomicFileTestFault::WriteRecord, AtomicFilePhase::PersistPreReplaceRecord},
        {AtomicFileTestFault::FlushRecord, AtomicFilePhase::PersistPreReplaceRecord},
    };

    for (const FaultCase& faultCase : cases)
    {
        CAPTURE(static_cast<int>(faultCase.m_Fault));
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "Existing.scene";
        WriteWholeFile(target, "authoritative-baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault = faultCase.m_Fault;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "replacement";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        Ant::IO::AtomicFilePrepareResult prepared =
            Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(prepared.GetError().m_Phase == faultCase.m_Phase);
        CHECK(ReadWholeFile(target) == "authoritative-baseline");
        CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
    }
}

TEST_CASE("Atomic preparation rejects a record beyond parser bounds before creating durable evidence", "[Core][IO][AtomicFileWriter][RecordLimits]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "WriterRecordLimit.scene";
    WriteWholeFile(target, "authoritative-baseline");

    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::WriterRecordLimitsExceeded;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;

    Ant::IO::AtomicFilePrepareResult prepared =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE_FALSE(prepared.HasValue());
    CHECK(prepared.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(prepared.GetError().m_Error ==
          Ant::IO::AtomicFileError::RecordLimitsExceeded);
    CHECK(prepared.GetError().m_Phase ==
          Ant::IO::AtomicFilePhase::PersistPreReplaceRecord);
    CHECK(ReadWholeFile(target) == "authoritative-baseline");
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}

TEST_CASE("Atomic file validation failure is proven before publication", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Validated.scene";
    WriteWholeFile(target, "baseline");

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "invalid-candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view observed) {
        CHECK(observed == "invalid-candidate");
        return Ant::Status::Failure("schema mismatch");
    };

    Ant::IO::AtomicFilePrepareResult prepared =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE_FALSE(prepared.HasValue());
    CHECK(prepared.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(prepared.GetError().m_Error == Ant::IO::AtomicFileError::ValidationFailed);
    CHECK(prepared.GetError().m_Phase == Ant::IO::AtomicFilePhase::ValidateCandidate);
    CHECK(prepared.GetError().m_Reason.find("schema mismatch") != std::string::npos);
    CHECK(ReadWholeFile(target) == "baseline");
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}

#if defined(_WIN32)
TEST_CASE("Atomic preparation reports exact candidate cleanup failure before returning", "[Core][IO][AtomicFileWriter][Cleanup]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "PrepareCleanup.scene";
    WriteWholeFile(target, "authoritative-baseline");
    const Ant::Guid operationId =
        Ant::Guid::Parse("12345678-1234-5678-9abc-def012345678").GetValue();
    const std::filesystem::path candidate =
        directory.GetPath() /
        (target.filename().native() + L".ant-candidate." +
         std::filesystem::path(operationId.ToString()).native());

    DWORD attributeError = ERROR_SUCCESS;
    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_OperationId = operationId;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "invalid-candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [&](std::string_view) {
        if (::SetFileAttributesW(candidate.c_str(), FILE_ATTRIBUTE_READONLY) == 0)
        {
            attributeError = ::GetLastError();
        }
        return Ant::Status::Failure("forced validation failure after candidate ownership");
    };
    request.m_TestHooks = &hooks;

    Ant::IO::AtomicFilePrepareResult prepared =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(attributeError == ERROR_SUCCESS);
    REQUIRE_FALSE(prepared.HasValue());
    const Ant::IO::AtomicFileResult& failure = prepared.GetError();
    CHECK(failure.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(failure.m_Error == Ant::IO::AtomicFileError::ValidationFailed);
    CHECK(failure.m_Phase == Ant::IO::AtomicFilePhase::ValidateCandidate);
    CHECK_FALSE(failure.m_Evidence.m_Warnings.empty());
    REQUIRE(std::filesystem::exists(candidate));
    CHECK(ReadWholeFile(candidate) == "invalid-candidate");
    CHECK(ReadNativeFileIdentity(candidate) == failure.m_Evidence.m_Candidate.m_File);
    CHECK(ReadWholeFile(target) == "authoritative-baseline");

    REQUIRE(::SetFileAttributesW(candidate.c_str(), FILE_ATTRIBUTE_NORMAL) != 0);
    REQUIRE(::DeleteFileW(candidate.c_str()) != 0);
}
#endif

TEST_CASE("Atomic file candidate collision never truncates the foreign sibling", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Collision.scene";
    const Ant::Guid operationId =
        Ant::Guid::Parse("11111111-2222-3333-4444-555555555555").GetValue();
    const std::filesystem::path collidingCandidate =
        directory.GetPath() /
        (target.filename().wstring() + L".ant-candidate." +
         std::filesystem::path(operationId.ToString()).wstring());
    WriteWholeFile(collidingCandidate, "foreign-candidate");

    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_OperationId = operationId;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "ours";
    request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;

    {
        Ant::IO::AtomicFilePrepareResult result = Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE(result.HasValue());
        Ant::IO::PreparedAtomicFile prepared = std::move(result.GetValue());
        CHECK(prepared.GetEvidence().m_CandidatePath != collidingCandidate);
        CHECK(ReadWholeFile(collidingCandidate) == "foreign-candidate");
    }

    CHECK(ReadWholeFile(collidingCandidate) == "foreign-candidate");
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}

#if defined(_WIN32)
TEST_CASE("Atomic replace never claims or removes a pre-existing backup hardlink", "[Core][IO][AtomicFileWriter][Cleanup]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "OwnedBackup.scene";
    WriteWholeFile(target, "authoritative-baseline");
    const Ant::Guid operationId =
        Ant::Guid::Parse("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee").GetValue();
    const std::filesystem::path backup =
        directory.GetPath() /
        (target.filename().wstring() + L".ant-backup." +
         std::filesystem::path(operationId.ToString()).wstring());
    REQUIRE(::CreateHardLinkW(backup.c_str(), target.c_str(), nullptr) != 0);
    const Ant::IO::FileIdentity targetIdentity = ReadNativeFileIdentity(target);
    const Ant::IO::FileIdentity backupIdentity = ReadNativeFileIdentity(backup);
    REQUIRE(targetIdentity == backupIdentity);

    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_OperationId = operationId;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult committed =
        Ant::IO::AtomicFileWriter::Write(request);
    CHECK(committed.m_Result.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(committed.m_Result.m_Error == Ant::IO::AtomicFileError::Conflict);
    CHECK(ReadWholeFile(target) == "authoritative-baseline");
    CHECK(ReadNativeFileIdentity(target) == targetIdentity);
    REQUIRE(std::filesystem::exists(backup));
    CHECK(ReadWholeFile(backup) == "authoritative-baseline");
    CHECK(ReadNativeFileIdentity(backup) == backupIdentity);
}

TEST_CASE("Atomic recovery concurrently authorizes the target and backup hard links", "[Core][IO][AtomicFileWriter][Authorization][Reconcile][HardLink]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Baseline.scene";
    const std::filesystem::path backup = directory.GetPath() / "Baseline.backup";
    WriteWholeFile(target, "authoritative-baseline");
    REQUIRE(::CreateHardLinkW(backup.c_str(), target.c_str(), nullptr) != 0);
    REQUIRE(ReadNativeFileIdentity(target) == ReadNativeFileIdentity(backup));

    AuthorizationCapture targetCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedTarget = AuthorizeTestPath(
        target,
        Ant::IO::AtomicPathRole::Target,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        targetCapture);
    REQUIRE(authorizedTarget.HasValue());

    AuthorizationCapture backupCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedBackup = AuthorizeTestPath(
        backup,
        Ant::IO::AtomicPathRole::Backup,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        backupCapture);
    REQUIRE(authorizedBackup.HasValue());
    CHECK(authorizedTarget.GetValue().GetView().m_File ==
          authorizedBackup.GetValue().GetView().m_File);
}
#endif

TEST_CASE("Atomic file backend proof fails closed before creating evidence", "[Core][IO][AtomicFileWriter]")
{
    const std::array faults = {
        Ant::IO::AtomicFileTestFault::UnsupportedBackend,
        Ant::IO::AtomicFileTestFault::UnprovableCanonicalIdentity,
        Ant::IO::AtomicFileTestFault::CrossVolume,
    };

    for (const Ant::IO::AtomicFileTestFault fault : faults)
    {
        CAPTURE(static_cast<int>(fault));
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "Unsupported.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault = fault;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        Ant::IO::AtomicFilePrepareResult result = Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(result.GetError().m_Error ==
              Ant::IO::AtomicFileError::UnsupportedAtomicReplace);
        CHECK(result.GetError().m_Phase == Ant::IO::AtomicFilePhase::ProbeBackend);
        CHECK(ReadWholeFile(target) == "baseline");
        CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
    }
}

#if defined(_WIN32)
TEST_CASE("Atomic preparation rejects real target and directory reparse points without following them", "[Core][IO][AtomicFileWriter][Reparse]")
{
    ScopedAtomicFileDirectory directory;
    constexpr DWORD AllowUnprivilegedCreate = 0x2u;

    SECTION("target file symbolic link")
    {
        const std::filesystem::path referent = directory.GetPath() / "Referent.scene";
        const std::filesystem::path target = directory.GetPath() / "Linked.scene";
        WriteWholeFile(referent, "referent-bytes");
        REQUIRE(::CreateSymbolicLinkW(
                    target.c_str(),
                    referent.c_str(),
                    AllowUnprivilegedCreate) != 0);

        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        Ant::IO::AtomicFilePrepareResult prepared =
            Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError().m_Outcome ==
              Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(prepared.GetError().m_Phase == Ant::IO::AtomicFilePhase::OpenBaseline);
        CHECK(ReadWholeFile(referent) == "referent-bytes");
        CHECK((::GetFileAttributesW(target.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    }

    SECTION("target parent directory junction")
    {
        const std::filesystem::path referentDirectory =
            directory.GetPath() / "RealDirectory";
        const std::filesystem::path linkedDirectory =
            directory.GetPath() / "LinkedDirectory";
        std::filesystem::create_directory(referentDirectory);
        const std::filesystem::path referent = referentDirectory / "Target.scene";
        WriteWholeFile(referent, "directory-referent");
        REQUIRE(CreateDirectoryJunction(
                    linkedDirectory,
                    referentDirectory) == ERROR_SUCCESS);

        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = linkedDirectory / "Target.scene";
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        Ant::IO::AtomicFilePrepareResult prepared =
            Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError().m_Outcome ==
              Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(prepared.GetError().m_Phase == Ant::IO::AtomicFilePhase::ProbeBackend);
        CHECK(ReadWholeFile(referent) == "directory-referent");
        CHECK((::GetFileAttributesW(linkedDirectory.c_str()) &
               FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    }
}

TEST_CASE("Atomic file rejects a real cross-volume record directory before replacement", "[Core][IO][AtomicFileWriter][CrossVolume]")
{
    ScopedAtomicFileDirectory temporaryVolume;
    ScopedAtomicFileDirectory workspaceVolume(
        std::filesystem::path(ANT_ENGINE_SOURCE_DIR) / "out" / "task7-cross-volume-tests");
    if (temporaryVolume.GetPath().root_name() == workspaceVolume.GetPath().root_name())
    {
        SKIP("the temporary and workspace fixtures resolve to the same volume");
    }

    const std::filesystem::path target =
        temporaryVolume.GetPath() / "CrossVolume.scene";
    WriteWholeFile(target, "authoritative-baseline");
    const Ant::IO::FileIdentity identity = ReadNativeFileIdentity(target);
    const Ant::IO::ContentFingerprint content =
        Ant::IO::AtomicFileWriter::ComputeFingerprint("authoritative-baseline");

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = workspaceVolume.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFilePrepareResult prepared =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE_FALSE(prepared.HasValue());
    CHECK(prepared.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(prepared.GetError().m_Error ==
          Ant::IO::AtomicFileError::UnsupportedAtomicReplace);
    CHECK(prepared.GetError().m_Phase == Ant::IO::AtomicFilePhase::ProbeBackend);
    CHECK(prepared.GetError().m_Reason.find("same volume") != std::string::npos);
    CHECK(ReadNativeFileIdentity(target) == identity);
    CHECK(Ant::IO::AtomicFileWriter::ComputeFingerprint(ReadWholeFile(target)) == content);
    CHECK(CountDirectoryEntries(temporaryVolume.GetPath()) == 1);
    CHECK(CountDirectoryEntries(workspaceVolume.GetPath()) == 0);
}
#endif

TEST_CASE("Atomic file install-if-absent publishes the exact prepared candidate", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Installed.scene";

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "installed-content";
    request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };

    Ant::IO::AtomicFilePrepareResult preparedResult =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(preparedResult.HasValue());
    Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());
    const Ant::IO::FileIdentity candidateIdentity =
        prepared.GetEvidence().m_Candidate.m_File;

    const Ant::IO::AtomicFileCommitResult commit =
        Ant::IO::AtomicFileWriter::Commit(std::move(prepared));
    const Ant::IO::AtomicFileResult& result = commit.m_Result;
    CHECK_FALSE(prepared.IsValid());
    CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
    CHECK(result.m_Error == Ant::IO::AtomicFileError::None);
    CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::Cleanup);
    CHECK(result.m_Evidence.m_ObservedTarget.m_File == candidateIdentity);
    CHECK(result.m_Evidence.m_ObservedTarget.m_Content ==
          Ant::IO::AtomicFileWriter::ComputeFingerprint("installed-content"));
    CHECK(commit.m_InstalledObjectRemoval.IsValid());
    CHECK(ReadWholeFile(target) == "installed-content");
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}

#if defined(_WIN32)
TEST_CASE("Atomic install returns a prebuilt exact rollback capability with inert destruction", "[Core][IO][AtomicFileWriter][Authorization]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path kept = directory.GetPath() / "Kept.scene";
    {
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = kept;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "keep-installed";
        request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        Ant::IO::AtomicFileCommitResult committed =
            Ant::IO::AtomicFileWriter::Write(request);
        INFO("outcome=" << static_cast<int>(committed.m_Result.m_Outcome));
        INFO("phase=" << static_cast<int>(committed.m_Result.m_Phase));
        INFO("native=" << committed.m_Result.m_NativeError);
        INFO("reason=" << committed.m_Result.m_Reason);
        const std::string firstWarning = committed.m_Result.m_Evidence.m_Warnings.empty()
            ? std::string{}
            : committed.m_Result.m_Evidence.m_Warnings.front();
        INFO("warning=" << firstWarning);
        REQUIRE(committed.m_Result.IsCommitted());
        REQUIRE(committed.m_InstalledObjectRemoval.IsValid());
    }
    CHECK(std::filesystem::exists(kept));
    CHECK(ReadWholeFile(kept) == "keep-installed");

    const std::filesystem::path removed = directory.GetPath() / "Removed.scene";
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = removed;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "remove-installed";
    request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFileCommitResult committed =
        Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(committed.m_Result.IsCommitted());
    REQUIRE(committed.m_InstalledObjectRemoval.IsValid());
    const Ant::IO::AtomicFileResult& removal =
        committed.m_InstalledObjectRemoval.Execute();
    CHECK(removal.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
    CHECK_FALSE(std::filesystem::exists(removed));
    CHECK(ReadWholeFile(kept) == "keep-installed");
}

TEST_CASE("Atomic install arms rollback from the retained handle without post-install allocation or reopen", "[Core][IO][AtomicFileWriter][Authorization][SourceGuard]")
{
    const std::filesystem::path sourcePath =
        std::filesystem::path(ANT_ENGINE_SOURCE_DIR) /
        "engine/Runtime/Core/Private/IO/AtomicFileWriter.cpp";
    std::string source = ReadWholeFile(sourcePath);
    // Source layout is checked independent of the checkout's Git line-ending convention.
    std::erase(source, '\r');
    const std::size_t rename = source.find(
        "nativeSucceeded = RenameOpenHandleNoReplace(");
    REQUIRE(rename != std::string::npos);
    const std::size_t finalAbsenceProof = source.rfind(
        "could not revalidate install-if-absent target absence",
        rename);
    REQUIRE(finalAbsenceProof != std::string::npos);
    const std::size_t renameEnd = source.find(": FALSE;", rename);
    REQUIRE(renameEnd != std::string::npos);
    const std::string_view criticalWindow(
        source.data() + finalAbsenceProof,
        renameEnd - finalAbsenceProof);
    CHECK(criticalWindow.find(".filename()") == std::string_view::npos);
    CHECK(criticalWindow.find(".native()") == std::string_view::npos);
    CHECK(criticalWindow.find("MakeUnique") == std::string_view::npos);
    CHECK(criticalWindow.find(".resize(") == std::string_view::npos);
    CHECK(criticalWindow.find(
              "bNamespaceMutationMayHaveOccurred = true;\n"
              "            nativeSucceeded = RenameOpenHandleNoReplace(") !=
          std::string_view::npos);
    const std::size_t prebuiltLeaf = source.rfind(
        "installTargetLeaf =",
        finalAbsenceProof);
    REQUIRE(prebuiltLeaf != std::string::npos);
    const std::size_t armed = source.find(
        "installedRemoval = ExactObjectRemovalCapability(std::move(installRemoval));",
        rename);
    REQUIRE(armed != std::string::npos);
    const std::string_view postInstall(source.data() + rename, armed - rename);
    CHECK(postInstall.find("VerifyExactOpenHandleWithoutAllocation(") !=
          std::string_view::npos);
    CHECK(postInstall.find("CaptureSnapshotFromHandle(") == std::string_view::npos);
    CHECK(postInstall.find("CaptureSnapshot(") == std::string_view::npos);
    CHECK(postInstall.find("MakeUnique") == std::string_view::npos);
    CHECK(postInstall.find(".resize(") == std::string_view::npos);
}

TEST_CASE("Atomic noexcept exact removal closes handles through allocation-free native status", "[Core][IO][AtomicFileWriter][Authorization][Cleanup][SourceGuard]")
{
    const std::filesystem::path sourcePath =
        std::filesystem::path(ANT_ENGINE_SOURCE_DIR) /
        "engine/Runtime/Core/Private/IO/AtomicFileWriter.cpp";
    const std::string source = ReadWholeFile(sourcePath);

    const std::size_t closeStart = source.find(
        "std::uint32_t CloseWithoutAllocation() noexcept");
    const std::size_t closeEnd = source.find("\n        private:", closeStart);
    REQUIRE(closeStart != std::string::npos);
    REQUIRE(closeEnd != std::string::npos);
    const std::string_view close(
        source.data() + closeStart,
        closeEnd - closeStart);
    CHECK(close.find("MakeNativeFailure") == std::string_view::npos);
    CHECK(close.find("std::string") == std::string_view::npos);

    const std::size_t dispositionStart = source.find(
        "ExactDispositionResult DisposeExactOpenHandle(");
    const std::size_t dispositionEnd = source.find(
        "[[nodiscard]] bool DeleteExactFile(",
        dispositionStart);
    REQUIRE(dispositionStart != std::string::npos);
    REQUIRE(dispositionEnd != std::string::npos);
    const std::string_view disposition(
        source.data() + dispositionStart,
        dispositionEnd - dispositionStart);
    CHECK(disposition.find("CloseWithoutAllocation()") != std::string_view::npos);
    CHECK(disposition.find(".Close()") == std::string_view::npos);

    const std::size_t executeStart = source.find(
        "const AtomicFileResult& ExactObjectRemovalCapability::Execute() noexcept");
    const std::size_t executeEnd = source.find(
        "PreparedAtomicFile::PreparedAtomicFile(",
        executeStart);
    REQUIRE(executeStart != std::string::npos);
    REQUIRE(executeEnd != std::string::npos);
    const std::string_view execute(
        source.data() + executeStart,
        executeEnd - executeStart);
    CHECK(execute.find("CloseWithoutAllocation()") != std::string_view::npos);
    CHECK(execute.find(".Close()") == std::string_view::npos);
}

TEST_CASE("Atomic noexcept candidate discard closes through allocation-free native status", "[Core][IO][AtomicFileWriter][Cleanup][SourceGuard]")
{
    const std::filesystem::path sourcePath =
        std::filesystem::path(ANT_ENGINE_SOURCE_DIR) /
        "engine/Runtime/Core/Private/IO/AtomicFileWriter.cpp";
    const std::string source = ReadWholeFile(sourcePath);
    const std::size_t discardStart = source.find(
        "auto discardOpenFile = [](NativeFileHandle& handle) noexcept");
    const std::size_t discardEnd = source.find(
        "checkpoint(AtomicFilePhase::WriteCandidate);",
        discardStart);
    REQUIRE(discardStart != std::string::npos);
    REQUIRE(discardEnd != std::string::npos);
    const std::string_view discard(
        source.data() + discardStart,
        discardEnd - discardStart);
    CHECK(discard.find("CloseWithoutAllocation()") != std::string_view::npos);
    CHECK(discard.find(".Close()") == std::string_view::npos);
}

TEST_CASE("Atomic noexcept handle facts retain only allocation-free failure views", "[Core][IO][AtomicFileWriter][Authorization][SourceGuard]")
{
    const std::filesystem::path sourcePath =
        std::filesystem::path(ANT_ENGINE_SOURCE_DIR) /
        "engine/Runtime/Core/Private/IO/AtomicFileWriter.cpp";
    const std::string source = ReadWholeFile(sourcePath);
    const std::size_t factsStart = source.find("struct HandleFacts final");
    const std::size_t queryStart = source.find(
        "HandleFacts QueryHandleFacts(HANDLE handle) noexcept",
        factsStart);
    const std::size_t queryEnd = source.find(
        "[[nodiscard]] NativeFileHandle OpenDirectory(",
        queryStart);
    REQUIRE(factsStart != std::string::npos);
    REQUIRE(queryStart != std::string::npos);
    REQUIRE(queryEnd != std::string::npos);

    const std::string_view facts(
        source.data() + factsStart,
        queryStart - factsStart);
    CHECK(facts.find("std::string_view m_FailureReason") !=
          std::string_view::npos);
    CHECK(facts.find("NativeFailure") == std::string_view::npos);

    const std::string_view query(
        source.data() + queryStart,
        queryEnd - queryStart);
    CHECK(query.find("MakeNativeFailure") == std::string_view::npos);
    CHECK(query.find("std::string") == std::string_view::npos);
    CHECK(query.find(".m_Reason") == std::string_view::npos);
}

TEST_CASE("Atomic noexcept leaf validation uses only the retained native path view", "[Core][IO][AtomicFileWriter][Authorization][SourceGuard]")
{
    const std::filesystem::path sourcePath =
        std::filesystem::path(ANT_ENGINE_SOURCE_DIR) /
        "engine/Runtime/Core/Private/IO/AtomicFileWriter.cpp";
    const std::string source = ReadWholeFile(sourcePath);
    const std::size_t leafStart = source.find(
        "bool IsSingleNormalizedLeaf(const std::filesystem::path& leaf) noexcept");
    const std::size_t leafEnd = source.find(
        "struct RelativeOpenResult final",
        leafStart);
    REQUIRE(leafStart != std::string::npos);
    REQUIRE(leafEnd != std::string::npos);
    const std::string_view leaf(
        source.data() + leafStart,
        leafEnd - leafStart);
    CHECK(leaf.find(
              "std::basic_string_view<PathChar> native(leaf.native())") !=
          std::string_view::npos);
    CHECK(leaf.find("std::wstring native") == std::string_view::npos);
    CHECK(leaf.find("leaf ==") == std::string_view::npos);
    CHECK(leaf.find("has_parent_path") == std::string_view::npos);
    CHECK(leaf.find("has_root_path") == std::string_view::npos);
}

TEST_CASE("Atomic committed install retains one exact handle against foreign process mutation until removal", "[Core][IO][AtomicFileWriter][Authorization][Cleanup][Process]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "ArmedInstall.scene";
    const std::filesystem::path renamed = directory.GetPath() / "ArmedInstall.renamed";
    const std::filesystem::path decoy = directory.GetPath() / "replacement-decoy.scene";
    WriteWholeFile(decoy, "decoy");

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "armed-install";
    request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFileCommitResult committed = Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(committed.m_Result.IsCommitted());
    REQUIRE(committed.m_InstalledObjectRemoval.IsValid());
    const Ant::IO::FileIdentity installedIdentity = ReadNativeFileIdentity(target);

    const HelperRunResult blockedWrite = RunStorageHelper({
        L"attempt-write", target.native(), L"foreign-write"});
    const HelperRunResult blockedRename = RunStorageHelper({
        L"attempt-rename", target.native(), renamed.native(), L"no-replace"});
    const HelperRunResult blockedReplace = RunStorageHelper({
        L"attempt-replace-file", decoy.native(), target.native()});
    const HelperRunResult blockedDelete = RunStorageHelper({
        L"attempt-delete", target.native()});
    INFO(blockedWrite.m_Output);
    INFO(blockedRename.m_Output);
    INFO(blockedReplace.m_Output);
    INFO(blockedDelete.m_Output);
    CHECK(blockedWrite.m_ExitCode != EXIT_SUCCESS);
    CHECK(blockedRename.m_ExitCode != EXIT_SUCCESS);
    CHECK(blockedReplace.m_ExitCode != EXIT_SUCCESS);
    CHECK(blockedDelete.m_ExitCode != EXIT_SUCCESS);
    CHECK(ReadWholeFile(target) == "armed-install");
    CHECK(ReadNativeFileIdentity(target) == installedIdentity);
    CHECK(ReadWholeFile(decoy) == "decoy");

    const Ant::IO::AtomicFileResult& removed =
        committed.m_InstalledObjectRemoval.Execute();
    CHECK(removed.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
    CHECK(removed.m_Error == Ant::IO::AtomicFileError::None);
    CHECK(removed.m_Reason.empty());
    CHECK_FALSE(std::filesystem::exists(target));
    CHECK(ReadWholeFile(decoy) == "decoy");
    const Ant::IO::AtomicFileResult& repeated =
        committed.m_InstalledObjectRemoval.Execute();
    CHECK(std::addressof(repeated) == std::addressof(removed));
}

TEST_CASE("Atomic Windows validation sharing blocks writers and characterizes the residual pathname race", "[Core][IO][AtomicFileWriter][Authorization][Process][ShareMode]")
{
    SECTION("production validation denies write but shares delete")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "Validation.scene";
        const std::filesystem::path foreign = directory.GetPath() / "foreign.scene";
        WriteWholeFile(target, "baseline");
        WriteWholeFile(foreign, "foreign-replacement");
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "ours";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        Ant::IO::AtomicFilePrepareResult preparedResult =
            Ant::IO::AtomicFileWriter::Prepare(request);
        REQUIRE(preparedResult.HasValue());
        Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());

        const HelperRunResult blockedWrite = RunStorageHelper({
            L"attempt-write", target.native(), L"foreign-write"});
        INFO(blockedWrite.m_Output);
        CHECK(blockedWrite.m_ExitCode != EXIT_SUCCESS);
        CHECK(ReadWholeFile(target) == "baseline");

        const HelperRunResult pathnameReplacement = RunStorageHelper({
            L"attempt-replace-file", foreign.native(), target.native()});
        INFO(pathnameReplacement.m_Output);
        CHECK(pathnameReplacement.m_ExitCode == EXIT_SUCCESS);
        CHECK(pathnameReplacement.m_Output.find("\"backend\":\"NTFS\"") != std::string::npos);
        CHECK(ReadWholeFile(target) == "foreign-replacement");
        CHECK_FALSE(std::filesystem::exists(foreign));
    }

    SECTION("validation handle denying delete blocks ReplaceFileW")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "DenyDelete.scene";
        const std::filesystem::path replacement = directory.GetPath() / "replacement.scene";
        const std::filesystem::path ready = directory.GetPath() / "ready.marker";
        const std::filesystem::path release = directory.GetPath() / "release.marker";
        WriteWholeFile(target, "baseline");
        WriteWholeFile(replacement, "replacement");
        const std::vector<std::wstring> holdArguments = {
            L"hold-handle",
            target.native(),
            L"1",
            L"0",
            ready.native(),
            release.native(),
            L"30000",
        };
        HelperChildProcess holder = HelperChildProcess::Start(holdArguments);
        REQUIRE(WaitForMarker(ready));
        const HelperRunResult blockedReplace = RunStorageHelper({
            L"attempt-replace-file", replacement.native(), target.native()});
        INFO(blockedReplace.m_Output);
        CHECK(blockedReplace.m_ExitCode != EXIT_SUCCESS);
        CHECK(ReadWholeFile(target) == "baseline");
        CHECK(ReadWholeFile(replacement) == "replacement");
        WriteWholeFile(release, "release");
        REQUIRE(holder.Wait());
        const std::string holderOutput = holder.ReadOutput();
        INFO(holderOutput);
        CHECK(holder.GetExitCode() == EXIT_SUCCESS);
        CHECK(holderOutput.find("\"backend\":\"NTFS\"") != std::string::npos);
        CHECK(holderOutput.find("\"volume\":\"") != std::string::npos);
    }
}

TEST_CASE("Atomic install-if-absent process race has one committed winner and one conflict loser", "[Core][IO][AtomicFileWriter][Process][ShareMode]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "InstallRace.scene";
    const std::vector<std::wstring> firstArguments = {
        L"atomic-write", L"install", target.native(), directory.GetPath().native(), L"first"};
    const std::vector<std::wstring> secondArguments = {
        L"atomic-write", L"install", target.native(), directory.GetPath().native(), L"second"};
    HelperChildProcess first = HelperChildProcess::Start(firstArguments);
    HelperChildProcess second = HelperChildProcess::Start(secondArguments);
    REQUIRE(first.Wait());
    REQUIRE(second.Wait());
    const DWORD firstExit = first.GetExitCode();
    const DWORD secondExit = second.GetExitCode();
    const std::string firstOutput = first.ReadOutput();
    const std::string secondOutput = second.ReadOutput();
    INFO(firstOutput);
    INFO(secondOutput);
    CHECK((firstExit == EXIT_SUCCESS) != (secondExit == EXIT_SUCCESS));
    const std::string combined = firstOutput + secondOutput;
    CHECK(combined.find("\"outcome\":\"Committed\"") != std::string::npos);
    CHECK(combined.find("\"outcome\":\"NotCommitted\"") != std::string::npos);
    CHECK(combined.find("\"error\":\"Conflict\"") != std::string::npos);
    REQUIRE(std::filesystem::exists(target));
    const std::string bytes = ReadWholeFile(target);
    CHECK((bytes == "first" || bytes == "second"));
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}
#endif

TEST_CASE("Atomic file replace-existing atomically replaces the baseline", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Replaced.scene";
    WriteWholeFile(target, "old-content");

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "new-content";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };

    const Ant::IO::AtomicFileCommitResult commit =
        Ant::IO::AtomicFileWriter::Write(request);
    const Ant::IO::AtomicFileResult& result = commit.m_Result;
    INFO("phase=" << static_cast<int>(result.m_Phase));
    INFO("native=" << result.m_NativeError);
    INFO("reason=" << result.m_Reason);
    for (const std::string& warning : result.m_Evidence.m_Warnings)
    {
        INFO("warning=" << warning);
    }
    CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
    CHECK(result.m_Error == Ant::IO::AtomicFileError::None);
    CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::Cleanup);
    CHECK(result.m_Evidence.m_ObservedTarget.m_File == result.m_Evidence.m_Candidate.m_File);
    CHECK(result.m_Evidence.m_ObservedTarget.m_Content == result.m_Evidence.m_Candidate.m_Content);
    CHECK(ReadWholeFile(target) == "new-content");
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}

#if defined(_WIN32)
TEST_CASE("Atomic file final revalidation preserves an externally replaced target", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "External.scene";
    const std::filesystem::path external = directory.GetPath() / "ExternalIncoming.scene";
    const std::filesystem::path displaced = directory.GetPath() / "ExternalDisplaced.scene";
    WriteWholeFile(target, "baseline");

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFilePrepareResult preparedResult =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(preparedResult.HasValue());
    Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());

    WriteWholeFile(external, "foreign-target");
    REQUIRE(::MoveFileExW(
                target.c_str(),
                displaced.c_str(),
                0) != 0);
    REQUIRE(::MoveFileExW(
                external.c_str(),
                target.c_str(),
                0) != 0);
    const Ant::IO::FileIdentity foreignIdentity = ReadNativeFileIdentity(target);

    const Ant::IO::AtomicFileCommitResult commit =
        Ant::IO::AtomicFileWriter::Commit(std::move(prepared));
    const Ant::IO::AtomicFileResult& result = commit.m_Result;
    CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(result.m_Error == Ant::IO::AtomicFileError::Conflict);
    CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::Cleanup);
    CHECK(ReadNativeFileIdentity(target) == foreignIdentity);
    CHECK(ReadWholeFile(target) == "foreign-target");
    CHECK(ReadNativeFileIdentity(displaced) == result.m_Evidence.m_Baseline.m_File);
    CHECK(ReadWholeFile(displaced) == "baseline");
    std::error_code removeError;
    CHECK(std::filesystem::remove(displaced, removeError));
    CHECK_FALSE(removeError);
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}
#endif

TEST_CASE("Atomic file install-if-absent conflict never mutates the winner", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "InstallRace.scene";

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "losing-candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFilePrepareResult preparedResult =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(preparedResult.HasValue());
    Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());

    WriteWholeFile(target, "concurrent-winner");
#if defined(_WIN32)
    const Ant::IO::FileIdentity winnerIdentity = ReadNativeFileIdentity(target);
#endif
    const Ant::IO::AtomicFileCommitResult commit =
        Ant::IO::AtomicFileWriter::Commit(std::move(prepared));
    const Ant::IO::AtomicFileResult& result = commit.m_Result;
    CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(result.m_Error == Ant::IO::AtomicFileError::Conflict);
#if defined(_WIN32)
    CHECK(ReadNativeFileIdentity(target) == winnerIdentity);
#endif
    CHECK(ReadWholeFile(target) == "concurrent-winner");
    CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
}

TEST_CASE("Atomic file namespace outcomes remain explicit and evidence based", "[Core][IO][AtomicFileWriter]")
{
    SECTION("clean native failure is proven NotCommitted")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "CleanFailure.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault = Ant::IO::AtomicFileTestFault::NamespaceNotCommitted;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        const Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& result = commit.m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(result.m_Error == Ant::IO::AtomicFileError::IoFailure);
        CHECK(ReadWholeFile(target) == "baseline");
        CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
    }

    SECTION("allocation failure after NotCommitted cleanup keeps the proven outcome")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target =
            directory.GetPath() / "PostNotCommittedCleanup.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault = Ant::IO::AtomicFileTestFault::
            PostNotCommittedCleanupResourceExhausted;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        const Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& result = commit.m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(result.m_Error == Ant::IO::AtomicFileError::IoFailure);
        CHECK(result.m_Evidence.m_ObservedTarget.m_File ==
              result.m_Evidence.m_Baseline.m_File);
        CHECK(ReadWholeFile(target) == "baseline");
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_BackupPath));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_RecordPath));
        CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
    }

    SECTION("reported native failure after replacement is proven Committed")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target =
            directory.GetPath() / "FailedWithEffects.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault =
            Ant::IO::AtomicFileTestFault::NamespaceFailureAfterReplacement;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        const Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& result = commit.m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
        CHECK(result.m_Error == Ant::IO::AtomicFileError::None);
        CHECK(result.m_NativeError != ERROR_SUCCESS);
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_BackupPath));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_RecordPath));
        CHECK(CountDirectoryEntries(directory.GetPath()) == 1);
    }

    SECTION("post-publication allocation failure returns Indeterminate and preserves recovery evidence")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target =
            directory.GetPath() / "PostPublicationAllocation.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault =
            Ant::IO::AtomicFileTestFault::PostNamespaceResourceExhausted;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        std::optional<Ant::IO::AtomicFileCommitResult> commit;
        bool bAllocationEscaped = false;
        try
        {
            commit.emplace(Ant::IO::AtomicFileWriter::Write(request));
        }
        catch (const std::bad_alloc&)
        {
            bAllocationEscaped = true;
        }
        CHECK(ReadWholeFile(target) == "candidate");
        CHECK_FALSE(bAllocationEscaped);
        REQUIRE(commit.has_value());
        const Ant::IO::AtomicFileResult& result = commit->m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::Indeterminate);
        CHECK(result.m_Error == Ant::IO::AtomicFileError::ResourceExhausted);
        CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::Reconcile);
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_CandidatePath));
        REQUIRE(std::filesystem::exists(result.m_Evidence.m_BackupPath));
        REQUIRE(std::filesystem::exists(result.m_Evidence.m_RecordPath));

        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            result.m_Evidence.m_RecordPath.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"Committed\"") !=
              std::string::npos);
        CHECK(ReadWholeFile(target) == "candidate");
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_BackupPath));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_RecordPath));
    }

    SECTION("allocation failure after candidate proof does not downgrade Committed")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target =
            directory.GetPath() / "PostProofAllocation.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault =
            Ant::IO::AtomicFileTestFault::PostCandidateProofResourceExhausted;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        std::optional<Ant::IO::AtomicFileCommitResult> commit;
        bool bAllocationEscaped = false;
        try
        {
            commit.emplace(Ant::IO::AtomicFileWriter::Write(request));
        }
        catch (const std::bad_alloc&)
        {
            bAllocationEscaped = true;
        }
        CHECK(ReadWholeFile(target) == "candidate");
        CHECK_FALSE(bAllocationEscaped);
        REQUIRE(commit.has_value());
        const Ant::IO::AtomicFileResult& result = commit->m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
        CHECK(result.m_Error == Ant::IO::AtomicFileError::None);
        CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::PersistObservedOutcome);
        CHECK(result.m_Evidence.m_ObservedTarget.m_File ==
              result.m_Evidence.m_Candidate.m_File);
        REQUIRE(std::filesystem::exists(result.m_Evidence.m_BackupPath));
        REQUIRE(std::filesystem::exists(result.m_Evidence.m_RecordPath));

        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            result.m_Evidence.m_RecordPath.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"Committed\"") !=
              std::string::npos);
        CHECK(ReadWholeFile(target) == "candidate");
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_BackupPath));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_RecordPath));
    }

    SECTION("install allocation failure before proof is Indeterminate and restartable")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target =
            directory.GetPath() / "InstallPostNamespace.scene";

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault =
            Ant::IO::AtomicFileTestFault::PostNamespaceResourceExhausted;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        const Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& result = commit.m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::Indeterminate);
        CHECK(result.m_Error == Ant::IO::AtomicFileError::ResourceExhausted);
        CHECK_FALSE(commit.m_InstalledObjectRemoval.IsValid());
        CHECK(ReadWholeFile(target) == "candidate");
        REQUIRE(std::filesystem::exists(result.m_Evidence.m_RecordPath));

        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            result.m_Evidence.m_RecordPath.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"Committed\"") !=
              std::string::npos);
        CHECK(ReadWholeFile(target) == "candidate");
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_RecordPath));
    }

    SECTION("long legal target leaves keep private record names within Windows limits")
    {
        ScopedAtomicFileDirectory directory;
        const auto parentSize=directory.GetPath().native().size();
        REQUIRE(parentSize < 230);
        const auto leafSize=std::min<std::size_t>(230, 252-parentSize);
        const auto target=directory.GetPath() / (std::string(leafSize-6, 'T') + ".scene");
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath=target;
        request.m_RecordDirectory=directory.GetPath();
        request.m_Operation=Ant::IO::AtomicFileOperation::InstallIfAbsent;
        request.m_Content="installed";
        request.m_Validator=[](std::string_view){return Ant::Status::Success();};
        {
            const auto install=Ant::IO::AtomicFileWriter::Write(request);
            INFO(install.m_Result.m_Reason);
            REQUIRE(install.m_Result.IsCommitted());
        }
        CHECK(ReadWholeFile(target)=="installed");
        request.m_Operation=Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Content="replaced";
        const auto replace=Ant::IO::AtomicFileWriter::Write(request);
        INFO(replace.m_Result.m_Reason);
        REQUIRE(replace.m_Result.IsCommitted());
        CHECK(ReadWholeFile(target)=="replaced");
    }

    SECTION("install target-leaf allocation failure before the syscall is proven NotCommitted")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() /
            (std::string(120, 'L') + ".scene");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault =
            Ant::IO::AtomicFileTestFault::InstallTargetLeafResourceExhausted;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        const Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& result = commit.m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(result.m_Error == Ant::IO::AtomicFileError::ResourceExhausted);
        CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::FinalRevalidate);
        CHECK_FALSE(commit.m_InstalledObjectRemoval.IsValid());
        CHECK_FALSE(std::filesystem::exists(target));
        REQUIRE(std::filesystem::exists(result.m_Evidence.m_CandidatePath));
        REQUIRE(std::filesystem::exists(result.m_Evidence.m_RecordPath));

        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            result.m_Evidence.m_RecordPath.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"NotCommitted\"") !=
              std::string::npos);
        CHECK_FALSE(std::filesystem::exists(target));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(result.m_Evidence.m_RecordPath));
    }

    SECTION("install allocation failure after proof remains Committed with removal capability")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target =
            directory.GetPath() / "InstallPostProof.scene";

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault =
            Ant::IO::AtomicFileTestFault::PostCandidateProofResourceExhausted;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        std::optional<Ant::IO::AtomicFileCommitResult> commit;
        commit.emplace(Ant::IO::AtomicFileWriter::Write(request));
        CHECK(commit->m_Result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
        CHECK(commit->m_Result.m_Error == Ant::IO::AtomicFileError::None);
        CHECK(commit->m_InstalledObjectRemoval.IsValid());
        CHECK(ReadWholeFile(target) == "candidate");
        const Ant::IO::AtomicFileEvidence evidence = commit->m_Result.m_Evidence;
        REQUIRE(std::filesystem::exists(evidence.m_RecordPath));
        commit.reset();

        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            evidence.m_RecordPath.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"Committed\"") !=
              std::string::npos);
        CHECK(ReadWholeFile(target) == "candidate");
        CHECK_FALSE(std::filesystem::exists(evidence.m_RecordPath));
    }

    SECTION("unresolved namespace state is preserved as Indeterminate")
    {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "Unknown.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault = Ant::IO::AtomicFileTestFault::NamespaceIndeterminate;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;

        const Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& result = commit.m_Result;
        CHECK(result.m_Outcome == Ant::IO::AtomicFileOutcome::Indeterminate);
        CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::Reconcile);
        CHECK_FALSE(result.m_Evidence.m_Warnings.empty());
        CHECK(std::filesystem::exists(result.m_Evidence.m_CandidatePath));
        CHECK(std::filesystem::exists(result.m_Evidence.m_BackupPath));
        CHECK(std::filesystem::exists(result.m_Evidence.m_RecordPath));
        CHECK(ReadWholeFile(target) == "injected-unknown-target");
    }
}

TEST_CASE("Atomic file committed cleanup failure preserves baseline backup evidence", "[Core][IO][AtomicFileWriter]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "CleanupWarning.scene";
    WriteWholeFile(target, "baseline-evidence");

    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "committed-content";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;

    const Ant::IO::AtomicFileCommitResult commit =
        Ant::IO::AtomicFileWriter::Write(request);
    const Ant::IO::AtomicFileResult& result = commit.m_Result;
    REQUIRE(result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
    CHECK(result.m_Phase == Ant::IO::AtomicFilePhase::Cleanup);
    CHECK_FALSE(result.m_Evidence.m_Warnings.empty());
    CHECK(ReadWholeFile(target) == "committed-content");
    REQUIRE(std::filesystem::exists(result.m_Evidence.m_BackupPath));
    CHECK(ReadWholeFile(result.m_Evidence.m_BackupPath) == "baseline-evidence");
#if defined(_WIN32)
    CHECK(ReadNativeFileIdentity(result.m_Evidence.m_BackupPath) ==
          result.m_Evidence.m_Baseline.m_File);
#endif
    CHECK(Ant::IO::AtomicFileWriter::ComputeFingerprint(
              ReadWholeFile(result.m_Evidence.m_BackupPath)) ==
          result.m_Evidence.m_Baseline.m_Content);
    CHECK(std::filesystem::exists(result.m_Evidence.m_RecordPath));
}


#if defined(_WIN32)
TEST_CASE("Atomic retained backup survives pathname substitution and reports true disposition failures", "[Core][IO][AtomicFileWriter][Cleanup][BackupRace]")
{
    const auto run = [](CleanupMutation mutation) {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "CleanupProvenance.scene";
        WriteWholeFile(target, "baseline-provenance");
        const Ant::IO::FileIdentity baselineIdentity = ReadNativeFileIdentity(target);

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_OperationId = Ant::Guid::NewGuid();
        const std::wstring operation =
            std::filesystem::path(hooks.m_OperationId.ToString()).native();
        CleanupMutationContext context;
        context.m_Mutation = mutation;
        context.m_BackupPath = directory.GetPath() /
            (target.filename().native() + L".ant-backup." + operation);
        context.m_PreservedPath = directory.GetPath() / "preserved-baseline.backup";
        hooks.m_CheckpointContext = &context;
        hooks.m_Checkpoint = &MutateCleanupEvidence;

        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "committed-provenance";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;
        Ant::IO::AtomicFileCommitResult committed = Ant::IO::AtomicFileWriter::Write(request);
        REQUIRE(context.m_bTriggered);
        REQUIRE(context.m_NativeError == ERROR_SUCCESS);
        REQUIRE(committed.m_Result.IsCommitted());
        CHECK(ReadWholeFile(target) == "committed-provenance");
        const bool bDispositionMustFail =
            mutation == CleanupMutation::MakeBackupReadOnly;
        CHECK(committed.m_Result.m_Evidence.m_Warnings.empty() !=
              bDispositionMustFail);
        CHECK(std::filesystem::exists(committed.m_Result.m_Evidence.m_RecordPath) ==
              bDispositionMustFail);

        if (mutation == CleanupMutation::RemoveBackupPath)
        {
            CHECK_FALSE(std::filesystem::exists(context.m_PreservedPath));
            CHECK_FALSE(std::filesystem::exists(context.m_BackupPath));
        }
        else if (mutation == CleanupMutation::SubstituteBackupPath)
        {
            CHECK_FALSE(std::filesystem::exists(context.m_PreservedPath));
            REQUIRE(std::filesystem::exists(context.m_BackupPath));
            CHECK(ReadWholeFile(context.m_BackupPath) == "foreign-backup-substitute");
            CHECK(ReadNativeFileIdentity(context.m_BackupPath) != baselineIdentity);
        }
        else if (mutation == CleanupMutation::ReplaceBackupPathWithReparsePoint)
        {
            if (context.m_NativeError == ERROR_PRIVILEGE_NOT_HELD ||
                context.m_NativeError == ERROR_INVALID_PARAMETER ||
                context.m_NativeError == ERROR_NOT_SUPPORTED)
            {
                SKIP("file symbolic links are unavailable for the reparse cleanup proof");
            }
            CHECK_FALSE(std::filesystem::exists(context.m_PreservedPath));
            const DWORD attributes = ::GetFileAttributesW(context.m_BackupPath.c_str());
            REQUIRE(attributes != INVALID_FILE_ATTRIBUTES);
            CHECK((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
        }
        else
        {
            REQUIRE(std::filesystem::exists(context.m_BackupPath));
            CHECK(ReadNativeFileIdentity(context.m_BackupPath) == baselineIdentity);
            CHECK(ReadWholeFile(context.m_BackupPath) == "baseline-provenance");
            REQUIRE(::SetFileAttributesW(
                        context.m_BackupPath.c_str(),
                        FILE_ATTRIBUTE_NORMAL) != 0);
        }
    };

    SECTION("moved exact backup is removed through the retained handle")
    {
        run(CleanupMutation::RemoveBackupPath);
    }
    SECTION("same pathname with a new identity is preserved before replacement")
    {
        run(CleanupMutation::SubstituteBackupPath);
    }
    SECTION("native disposition failure is reported without downgrading commit")
    {
        run(CleanupMutation::MakeBackupReadOnly);
    }
    SECTION("reparse-point substitution is never followed before replacement")
    {
        run(CleanupMutation::ReplaceBackupPathWithReparsePoint);
    }
}
#endif

#if defined(_WIN32)
TEST_CASE("Atomic recovery requires authorized inspection and a complete bound role set", "[Core][IO][AtomicFileWriter][Authorization][Reconcile]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Recovered.scene";
    WriteWholeFile(target, "baseline");

    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "committed-candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult interrupted =
        Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(interrupted.m_Result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
    const Ant::IO::AtomicFileEvidence evidence = interrupted.m_Result.m_Evidence;
    REQUIRE(std::filesystem::exists(evidence.m_RecordPath));
    REQUIRE(std::filesystem::exists(evidence.m_BackupPath));
    REQUIRE_FALSE(std::filesystem::exists(evidence.m_CandidatePath));

    AuthorizationCapture recordCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedRecord = AuthorizeTestPath(
        evidence.m_RecordPath,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        recordCapture);
    REQUIRE(authorizedRecord.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspected =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorizedRecord.GetValue()));
    REQUIRE(inspected.HasValue());
    CHECK(inspected.GetValue().GetOperationId() == evidence.m_OperationId);
    CHECK(inspected.GetValue().GetOperation() ==
          Ant::IO::AtomicFileOperation::ReplaceExisting);
    CHECK(inspected.GetValue().GetEvidence().m_TargetPath == evidence.m_TargetPath);
    CHECK(inspected.GetValue().GetRecordSnapshot().m_File.IsValid());

    std::vector<Ant::IO::AuthorizedAtomicPath> roles;
    roles.reserve(3);
    AuthorizationCapture targetCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedTarget = AuthorizeTestPath(
        evidence.m_TargetPath,
        Ant::IO::AtomicPathRole::Target,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        targetCapture);
    REQUIRE(authorizedTarget.HasValue());
    roles.push_back(std::move(authorizedTarget.GetValue()));
    AuthorizationCapture candidateCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedCandidate = AuthorizeTestPath(
        evidence.m_CandidatePath,
        Ant::IO::AtomicPathRole::Candidate,
        Ant::IO::AtomicPathExpectedState::AbsentLeaf,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        candidateCapture);
    REQUIRE(authorizedCandidate.HasValue());
    roles.push_back(std::move(authorizedCandidate.GetValue()));
    AuthorizationCapture backupCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedBackup = AuthorizeTestPath(
        evidence.m_BackupPath,
        Ant::IO::AtomicPathRole::Backup,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        backupCapture);
    REQUIRE(authorizedBackup.HasValue());
    roles.push_back(std::move(authorizedBackup.GetValue()));

    Ant::IO::AtomicReconcileAuthorizationResult bound =
        Ant::IO::AtomicFileWriter::BindAuthorizedReconcile(
            std::move(inspected.GetValue()),
            std::move(roles));
    REQUIRE(bound.HasValue());
    Ant::IO::AuthorizedAtomicReconcile capability =
        std::move(bound.GetValue());
    CHECK(capability.IsValid());
    Ant::IO::AtomicFileResult reconciled =
        Ant::IO::AtomicFileWriter::ReconcileAuthorized(std::move(capability));
    CHECK_FALSE(capability.IsValid());
    CHECK(reconciled.m_Outcome == Ant::IO::AtomicFileOutcome::Committed);
    CHECK(ReadWholeFile(target) == "committed-candidate");
    CHECK_FALSE(std::filesystem::exists(evidence.m_BackupPath));
    CHECK_FALSE(std::filesystem::exists(evidence.m_RecordPath));
    CHECK(Ant::IO::AtomicFileWriter::ReconcileAuthorized(std::move(capability)).m_Error ==
          Ant::IO::AtomicFileError::Conflict);
}

TEST_CASE("Atomic reconciliation final-result exhaustion preserves authoritative proof", "[Core][IO][AtomicFileWriter][Authorization][Reconcile][Allocation]")
{
    auto run = [](bool bRestoreBaseline) {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "FinalResult.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;
        Ant::IO::AtomicFileCommitResult interrupted =
            Ant::IO::AtomicFileWriter::Write(request);
        REQUIRE(interrupted.m_Result.IsCommitted());
        const Ant::IO::AtomicFileEvidence evidence = interrupted.m_Result.m_Evidence;
        REQUIRE(std::filesystem::exists(evidence.m_RecordPath));
        REQUIRE(std::filesystem::exists(evidence.m_BackupPath));

        if (bRestoreBaseline)
        {
            std::string preReplaceRecord = ReadWholeFile(evidence.m_RecordPath);
            RechecksumAtomicRecordHeader(preReplaceRecord);
            WriteWholeFile(evidence.m_RecordPath, preReplaceRecord);
            REQUIRE(::DeleteFileW(target.c_str()) != 0);
            REQUIRE(::MoveFileExW(
                        evidence.m_BackupPath.c_str(),
                        target.c_str(),
                        0) != 0);
        }

        const Ant::IO::AtomicFileResult reconciled = ReconcileRecordWithFault(
            evidence.m_RecordPath,
            Ant::IO::AtomicFileTestFault::ReconcileFinalResultResourceExhausted);
        CHECK(reconciled.m_Outcome ==
              (bRestoreBaseline
                   ? Ant::IO::AtomicFileOutcome::NotCommitted
                   : Ant::IO::AtomicFileOutcome::Committed));
        CHECK(reconciled.m_Error == Ant::IO::AtomicFileError::None);
        CHECK(ReadWholeFile(target) == (bRestoreBaseline ? "baseline" : "candidate"));
        CHECK_FALSE(std::filesystem::exists(evidence.m_RecordPath));
        CHECK_FALSE(std::filesystem::exists(evidence.m_BackupPath));
    };

    SECTION("candidate target remains proven Committed")
    {
        run(false);
    }
    SECTION("baseline target remains proven NotCommitted")
    {
        run(true);
    }
}

TEST_CASE("Atomic reconciliation record-cleanup allocation failure is contained and preserves proof", "[Core][IO][AtomicFileWriter][Authorization][Reconcile][Allocation][Cleanup]")
{
    auto run = [](bool bRestoreBaseline) {
        ScopedAtomicFileDirectory directory;
        const std::filesystem::path target = directory.GetPath() / "CleanupSnapshot.scene";
        WriteWholeFile(target, "baseline");

        Ant::IO::AtomicFileTestHooks hooks;
        hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = target;
        request.m_RecordDirectory = directory.GetPath();
        request.m_Content = "candidate";
        request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
        request.m_TestHooks = &hooks;
        Ant::IO::AtomicFileCommitResult interrupted =
            Ant::IO::AtomicFileWriter::Write(request);
        REQUIRE(interrupted.m_Result.IsCommitted());
        const Ant::IO::AtomicFileEvidence evidence = interrupted.m_Result.m_Evidence;
        REQUIRE(std::filesystem::exists(evidence.m_RecordPath));
        REQUIRE(std::filesystem::exists(evidence.m_BackupPath));

        if (bRestoreBaseline)
        {
            std::string preReplaceRecord = ReadWholeFile(evidence.m_RecordPath);
            RechecksumAtomicRecordHeader(preReplaceRecord);
            WriteWholeFile(evidence.m_RecordPath, preReplaceRecord);
            REQUIRE(::DeleteFileW(target.c_str()) != 0);
            REQUIRE(::MoveFileExW(
                        evidence.m_BackupPath.c_str(),
                        target.c_str(),
                        0) != 0);
        }

        const Ant::IO::AtomicFileResult reconciled = ReconcileRecordWithFault(
            evidence.m_RecordPath,
            Ant::IO::AtomicFileTestFault::ReconcileRecordCleanupResourceExhausted);
        CHECK(reconciled.m_Outcome ==
              (bRestoreBaseline
                   ? Ant::IO::AtomicFileOutcome::NotCommitted
                   : Ant::IO::AtomicFileOutcome::Committed));
        CHECK(reconciled.m_Error == Ant::IO::AtomicFileError::None);
        CHECK(ReadWholeFile(target) == (bRestoreBaseline ? "baseline" : "candidate"));
        CHECK(std::filesystem::exists(evidence.m_RecordPath));
        CHECK_FALSE(std::filesystem::exists(evidence.m_BackupPath));

        const Ant::IO::AtomicFileResult restarted = ReconcileRecordWithFault(
            evidence.m_RecordPath,
            Ant::IO::AtomicFileTestFault::None);
        CHECK(restarted.m_Outcome ==
              (bRestoreBaseline
                   ? Ant::IO::AtomicFileOutcome::NotCommitted
                   : Ant::IO::AtomicFileOutcome::Committed));
        CHECK(restarted.m_Error == Ant::IO::AtomicFileError::None);
        CHECK(ReadWholeFile(target) == (bRestoreBaseline ? "baseline" : "candidate"));
        CHECK_FALSE(std::filesystem::exists(evidence.m_RecordPath));
        CHECK_FALSE(std::filesystem::exists(evidence.m_BackupPath));
    };

    SECTION("candidate target remains proven Committed")
    {
        run(false);
    }
    SECTION("baseline target remains proven NotCommitted")
    {
        run(true);
    }
}

TEST_CASE("Atomic reconciliation binding rejects two absent roles that alias one namespace leaf", "[Core][IO][AtomicFileWriter][Authorization][Reconcile]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "AliasedRoles.scene";
    WriteWholeFile(target, "baseline");
    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult interrupted =
        Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(interrupted.m_Result.IsCommitted());
    const Ant::IO::AtomicFileEvidence evidence = interrupted.m_Result.m_Evidence;
    REQUIRE_FALSE(std::filesystem::exists(evidence.m_CandidatePath));
    REQUIRE(std::filesystem::exists(evidence.m_BackupPath));
    REQUIRE(std::filesystem::exists(evidence.m_RecordPath));

    const std::filesystem::path preservedBackup =
        directory.GetPath() / "preserved-baseline.backup";
    REQUIRE(::MoveFileExW(
                evidence.m_BackupPath.c_str(),
                preservedBackup.c_str(),
                0) != 0);
    const std::u8string candidateUtf8Native = evidence.m_CandidatePath.u8string();
    const std::string candidateUtf8(
        reinterpret_cast<const char*>(candidateUtf8Native.data()),
        candidateUtf8Native.size());
    const std::string aliasedRecord = ReplaceAtomicRecordRolePath(
        ReadWholeFile(evidence.m_RecordPath),
        Ant::IO::AtomicPathRole::Backup,
        candidateUtf8);
    WriteWholeFile(evidence.m_RecordPath, aliasedRecord);

    AuthorizationCapture recordCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedRecord = AuthorizeTestPath(
        evidence.m_RecordPath,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        recordCapture);
    REQUIRE(authorizedRecord.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspected =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorizedRecord.GetValue()));
    REQUIRE(inspected.HasValue());

    std::vector<Ant::IO::AuthorizedAtomicPath> roles;
    roles.reserve(3);
    AuthorizationCapture targetCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedTarget = AuthorizeTestPath(
        evidence.m_TargetPath,
        Ant::IO::AtomicPathRole::Target,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        targetCapture);
    REQUIRE(authorizedTarget.HasValue());
    roles.push_back(std::move(authorizedTarget.GetValue()));
    AuthorizationCapture candidateCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedCandidate = AuthorizeTestPath(
        evidence.m_CandidatePath,
        Ant::IO::AtomicPathRole::Candidate,
        Ant::IO::AtomicPathExpectedState::AbsentLeaf,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        candidateCapture);
    REQUIRE(authorizedCandidate.HasValue());
    roles.push_back(std::move(authorizedCandidate.GetValue()));
    AuthorizationCapture backupCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedBackup = AuthorizeTestPath(
        evidence.m_CandidatePath,
        Ant::IO::AtomicPathRole::Backup,
        Ant::IO::AtomicPathExpectedState::AbsentLeaf,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        backupCapture);
    REQUIRE(authorizedBackup.HasValue());
    roles.push_back(std::move(authorizedBackup.GetValue()));

    Ant::IO::AtomicReconcileAuthorizationResult bound =
        Ant::IO::AtomicFileWriter::BindAuthorizedReconcile(
            std::move(inspected.GetValue()),
            std::move(roles));
    REQUIRE_FALSE(bound.HasValue());
    CHECK(bound.GetError().m_Error == Ant::IO::AtomicFileError::Conflict);
    CHECK(std::filesystem::exists(preservedBackup));
    CHECK(ReadWholeFile(preservedBackup) == "baseline");
    CHECK(ReadWholeFile(target) == "candidate");
}

TEST_CASE("Atomic recovery helper releases detached scan handles before a fresh authorized reconcile", "[Core][IO][AtomicFileWriter][Authorization][Reconcile][Process]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "FreshRecovery.scene";
    WriteWholeFile(target, "baseline");
    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "fresh-candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult interrupted =
        Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(interrupted.m_Result.IsCommitted());
    const Ant::IO::AtomicFileEvidence evidence = interrupted.m_Result.m_Evidence;
    REQUIRE(std::filesystem::exists(evidence.m_RecordPath));
    REQUIRE(std::filesystem::exists(evidence.m_BackupPath));

    const HelperRunResult recovered = RunStorageHelper({
        L"recover-record",
        evidence.m_RecordPath.native(),
    });
    INFO(recovered.m_Output);
    CHECK(recovered.m_ExitCode == EXIT_SUCCESS);
    CHECK(recovered.m_Output.find("\"mode\":\"recover-record\"") != std::string::npos);
    CHECK(recovered.m_Output.find("\"success\":true") != std::string::npos);
    CHECK(recovered.m_Output.find("\"outcome\":\"Committed\"") != std::string::npos);
    CHECK(recovered.m_Output.find("\"projection_roles\":4") != std::string::npos);
    CHECK(recovered.m_Output.find("\"scan_handles_released\":true") != std::string::npos);
    CHECK(ReadWholeFile(target) == "fresh-candidate");
    CHECK_FALSE(std::filesystem::exists(evidence.m_BackupPath));
    CHECK_FALSE(std::filesystem::exists(evidence.m_RecordPath));

    const Ant::IO::FileIdentity targetIdentity = ReadNativeFileIdentity(target);
    const HelperRunResult secondRestart = RunStorageHelper({
        L"recover-record",
        evidence.m_RecordPath.native(),
    });
    INFO(secondRestart.m_Output);
    CHECK(secondRestart.m_ExitCode != EXIT_SUCCESS);
    CHECK(ReadWholeFile(target) == "fresh-candidate");
    CHECK(ReadNativeFileIdentity(target) == targetIdentity);
}

TEST_CASE("Atomic retained record handle blocks foreign process mutation while a projection stays inert", "[Core][IO][AtomicFileWriter][Authorization][Projection][Process]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "RetainedRecord.scene";
    WriteWholeFile(target, "baseline");
    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult interrupted = Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(interrupted.m_Result.IsCommitted());
    const std::filesystem::path record = interrupted.m_Result.m_Evidence.m_RecordPath;
    const std::string recordBytes = ReadWholeFile(record);

    AuthorizationCapture capture;
    Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
        record,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        capture);
    REQUIRE(authorized.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspected =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    REQUIRE(inspected.HasValue());
    Ant::IO::InspectedAtomicRecordManifest manifest = std::move(inspected.GetValue());
    Ant::IO::AtomicRecordManifestProjectionResult projectionResult =
        manifest.CopyDetachedProjection();
    REQUIRE(projectionResult.HasValue());
    Ant::IO::AtomicRecordManifestProjection projection =
        std::move(projectionResult.GetValue());
    const std::filesystem::path renamed = directory.GetPath() / "retained-renamed.record";

    const HelperRunResult blockedWrite = RunStorageHelper({
        L"attempt-write",
        record.native(),
        L"foreign",
    });
    const HelperRunResult blockedRename = RunStorageHelper({
        L"attempt-rename",
        record.native(),
        renamed.native(),
        L"no-replace",
    });
    const HelperRunResult blockedDelete = RunStorageHelper({
        L"attempt-delete",
        record.native(),
    });
    INFO(blockedWrite.m_Output);
    INFO(blockedRename.m_Output);
    INFO(blockedDelete.m_Output);
    CHECK(blockedWrite.m_ExitCode != EXIT_SUCCESS);
    CHECK(blockedRename.m_ExitCode != EXIT_SUCCESS);
    CHECK(blockedDelete.m_ExitCode != EXIT_SUCCESS);
    CHECK(ReadWholeFile(record) == recordBytes);

    manifest.Reset();
    REQUIRE(projection.IsValid());
    const HelperRunResult releasedRename = RunStorageHelper({
        L"attempt-rename",
        record.native(),
        renamed.native(),
        L"no-replace",
    });
    INFO(releasedRename.m_Output);
    CHECK(releasedRename.m_ExitCode == EXIT_SUCCESS);
    REQUIRE(std::filesystem::exists(renamed));
    const HelperRunResult restoreName = RunStorageHelper({
        L"attempt-rename",
        renamed.native(),
        record.native(),
        L"no-replace",
    });
    INFO(restoreName.m_Output);
    CHECK(restoreName.m_ExitCode == EXIT_SUCCESS);
    CHECK(ReadWholeFile(record) == recordBytes);
}

TEST_CASE("Atomic detached projection survives helper-proven target and absent-parent handle release", "[Core][IO][AtomicFileWriter][Authorization][Projection][Process][ShareMode]")
{
    ScopedAtomicFileDirectory directory;
    constexpr std::string_view Stem = "ProjectionHandleRelease";
    const std::filesystem::path target =
        directory.GetPath() / "ProjectionHandleRelease.scene";
    const std::filesystem::path record =
        directory.GetPath() / "ProjectionHandleRelease.record";
    Ant::IO::AtomicRecordInspectionResult inspected =
        InspectProjectionRecordWithFault(
            directory,
            Stem,
            Ant::IO::AtomicFileTestFault::None);
    REQUIRE(inspected.HasValue());
    Ant::IO::AtomicRecordManifestProjectionResult projected =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE(projected.HasValue());
    Ant::IO::AtomicRecordManifestProjection projection =
        std::move(projected.GetValue());
    REQUIRE(projection.IsValid());
    const Ant::Guid operationId = projection.GetOperationId();
    const std::vector<std::uint8_t> stablePrefix(
        projection.GetStablePrefixBytes().begin(),
        projection.GetStablePrefixBytes().end());

    AuthorizationCapture targetCapture;
    Ant::IO::AtomicPathAuthorizationResult targetAuthorization = AuthorizeTestPath(
        target,
        Ant::IO::AtomicPathRole::Target,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        targetCapture);
    REQUIRE(targetAuthorization.HasValue());
    Ant::IO::AuthorizedAtomicPath targetToken =
        std::move(targetAuthorization.GetValue());

    const std::filesystem::path absentParent =
        directory.GetPath() / "ProjectionAbsentParent";
    const std::filesystem::path renamedAbsentParent =
        directory.GetPath() / "ProjectionAbsentParent.renamed";
    REQUIRE(std::filesystem::create_directory(absentParent));
    AuthorizationCapture absentCapture;
    Ant::IO::AtomicPathAuthorizationResult absentAuthorization = AuthorizeTestPath(
        absentParent / "Missing.scene",
        Ant::IO::AtomicPathRole::Backup,
        Ant::IO::AtomicPathExpectedState::AbsentLeaf,
        Ant::IO::AtomicPathPurpose::ReconcileParticipant,
        absentCapture);
    REQUIRE(absentAuthorization.HasValue());
    Ant::IO::AuthorizedAtomicPath absentToken =
        std::move(absentAuthorization.GetValue());

    const std::filesystem::path renamedTarget =
        directory.GetPath() / "ProjectionHandleRelease.scene.renamed";
    const auto expectRenameBlocked = [](const std::filesystem::path& source,
                                        const std::filesystem::path& destination) {
        const HelperRunResult blocked = RunStorageHelper({
            L"attempt-rename",
            source.native(),
            destination.native(),
        });
        INFO(blocked.m_Output);
        CHECK(blocked.m_ExitCode != EXIT_SUCCESS);
        CHECK(blocked.m_Output.find("\"native\":32") != std::string::npos);
        CHECK(std::filesystem::exists(source));
        CHECK_FALSE(std::filesystem::exists(destination));
    };
    expectRenameBlocked(target, renamedTarget);
    expectRenameBlocked(absentParent, renamedAbsentParent);
    const HelperRunResult blockedParentRemoval = RunStorageHelper({
        L"attempt-remove-directory",
        absentParent.native(),
    });
    INFO(blockedParentRemoval.m_Output);
    CHECK(blockedParentRemoval.m_ExitCode != EXIT_SUCCESS);
    CHECK(blockedParentRemoval.m_Output.find("\"native\":32") != std::string::npos);
    CHECK(std::filesystem::exists(absentParent));

    inspected.GetValue().Reset();
    targetToken.Reset();
    absentToken.Reset();
    CHECK_FALSE(inspected.GetValue().IsValid());
    CHECK_FALSE(targetToken.IsValid());
    CHECK_FALSE(absentToken.IsValid());
    CHECK(projection.IsValid());

    const auto expectRenameSucceeded = [](const std::filesystem::path& source,
                                          const std::filesystem::path& destination) {
        const HelperRunResult renamed = RunStorageHelper({
            L"attempt-rename",
            source.native(),
            destination.native(),
        });
        INFO(renamed.m_Output);
        CHECK(renamed.m_ExitCode == EXIT_SUCCESS);
        CHECK_FALSE(std::filesystem::exists(source));
        CHECK(std::filesystem::exists(destination));
    };
    expectRenameSucceeded(target, renamedTarget);
    expectRenameSucceeded(absentParent, renamedAbsentParent);

    const HelperRunResult removedParent = RunStorageHelper({
        L"attempt-remove-directory",
        renamedAbsentParent.native(),
    });
    INFO(removedParent.m_Output);
    CHECK(removedParent.m_ExitCode == EXIT_SUCCESS);
    CHECK_FALSE(std::filesystem::exists(renamedAbsentParent));
    CHECK(projection.GetOperationId() == operationId);
    CHECK(std::ranges::equal(
        projection.GetStablePrefixBytes(),
        stablePrefix));
    CHECK(std::filesystem::exists(record));
}

TEST_CASE("Atomic fresh reconciliation never appends duplicate outcomes when foreign cleanup evidence is retained", "[Core][IO][AtomicFileWriter][Authorization][Reconcile][Cleanup][Process]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "IdempotentCleanup.scene";
    WriteWholeFile(target, "baseline");
    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult interrupted = Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(interrupted.m_Result.IsCommitted());
    const Ant::IO::AtomicFileEvidence evidence = interrupted.m_Result.m_Evidence;
    REQUIRE_FALSE(std::filesystem::exists(evidence.m_CandidatePath));
    WriteWholeFile(evidence.m_CandidatePath, "foreign-cleanup-substitute");
    const Ant::IO::FileIdentity foreignIdentity =
        ReadNativeFileIdentity(evidence.m_CandidatePath);
    const std::string recordBefore = ReadWholeFile(evidence.m_RecordPath);

    const HelperRunResult first = RunStorageHelper({
        L"recover-record",
        evidence.m_RecordPath.native(),
    });
    INFO(first.m_Output);
    REQUIRE(first.m_ExitCode == EXIT_SUCCESS);
    CHECK(first.m_Output.find("\"outcome\":\"Committed\"") != std::string::npos);
    REQUIRE(std::filesystem::exists(evidence.m_RecordPath));
    REQUIRE(std::filesystem::exists(evidence.m_CandidatePath));
    CHECK(ReadNativeFileIdentity(evidence.m_CandidatePath) == foreignIdentity);
    CHECK(ReadWholeFile(evidence.m_CandidatePath) == "foreign-cleanup-substitute");
    const std::string recordAfterFirst = ReadWholeFile(evidence.m_RecordPath);
    CHECK(recordAfterFirst == recordBefore);

    const HelperRunResult second = RunStorageHelper({
        L"recover-record",
        evidence.m_RecordPath.native(),
    });
    INFO(second.m_Output);
    REQUIRE(second.m_ExitCode == EXIT_SUCCESS);
    CHECK(second.m_Output.find("\"outcome\":\"Committed\"") != std::string::npos);
    CHECK(ReadWholeFile(evidence.m_RecordPath) == recordAfterFirst);
    CHECK(ReadNativeFileIdentity(evidence.m_CandidatePath) == foreignIdentity);
    CHECK(ReadWholeFile(evidence.m_CandidatePath) == "foreign-cleanup-substitute");
    CHECK(ReadWholeFile(target) == "candidate");
}

TEST_CASE("Atomic process termination reconciles all six durable writer checkpoints", "[Core][IO][AtomicFileWriter][Authorization][Reconcile][KillRestart][Process]")
{
    struct CheckpointCase final
    {
        const wchar_t* m_Name;
        bool m_bReleaseBeforeKill = false;
        std::optional<Ant::IO::AtomicFileOutcome> m_ExpectedRecovery;
    };
    const std::array<CheckpointCase, 6> cases = {{
        {L"readbackcandidate", false, std::nullopt},
        {L"finalrevalidate", false, Ant::IO::AtomicFileOutcome::NotCommitted},
        {L"namespacereplace", true, std::nullopt},
        {L"persistobservedoutcome", false, Ant::IO::AtomicFileOutcome::Committed},
        {L"cleanup", false, Ant::IO::AtomicFileOutcome::Committed},
        {L"cleanup2", false, Ant::IO::AtomicFileOutcome::Committed},
    }};

    struct PathState final
    {
        bool m_bPresent = false;
        Ant::IO::FileIdentity m_Identity;
        std::string m_Bytes;

        bool operator==(const PathState&) const = default;
    };
    auto capturePathState = [](const std::filesystem::path& path) {
        PathState state;
        state.m_bPresent = std::filesystem::exists(path);
        if (state.m_bPresent)
        {
            state.m_Identity = ReadNativeFileIdentity(path);
            state.m_Bytes = ReadWholeFile(path);
        }
        return state;
    };

    ScopedAtomicFileDirectory root;
    for (std::size_t caseIndex = 0; caseIndex < cases.size(); ++caseIndex)
    {
        const CheckpointCase& checkpoint = cases[caseIndex];
        CAPTURE(caseIndex, checkpoint.m_Name);
        const std::filesystem::path directory =
            root.GetPath() / ("case-" + std::to_string(caseIndex));
        std::filesystem::create_directories(directory);
        const std::filesystem::path target = directory / "Killed.scene";
        const std::filesystem::path ready = directory / "ready.marker";
        const std::filesystem::path release = directory / "release.marker";
        WriteWholeFile(target, "baseline");
        const Ant::IO::FileIdentity baselineIdentity = ReadNativeFileIdentity(target);

        const std::vector<std::wstring> arguments = {
            L"atomic-write",
            L"replace",
            target.native(),
            directory.native(),
            L"candidate",
            checkpoint.m_Name,
            ready.native(),
            release.native(),
            L"30000",
        };
        HelperChildProcess writer = HelperChildProcess::Start(arguments);
        REQUIRE(WaitForMarker(ready));
        if (checkpoint.m_bReleaseBeforeKill)
        {
            WriteWholeFile(release, "release");
        }
        REQUIRE(writer.Terminate());
        REQUIRE(writer.GetExitCode() == 197u);

        std::vector<std::filesystem::path> records =
            FindPathsContaining(directory, L".ant-replace.");
        records.erase(
            std::remove_if(
                records.begin(),
                records.end(),
                [](const std::filesystem::path& path) {
                    return path.extension() != ".record";
                }),
            records.end());

        if (caseIndex == 0)
        {
            CHECK(records.empty());
            CHECK(ReadWholeFile(target) == "baseline");
            CHECK(ReadNativeFileIdentity(target) == baselineIdentity);
            const std::vector<std::filesystem::path> candidates =
                FindPathsContaining(directory, L".ant-candidate.");
            REQUIRE(candidates.size() == 1);
            const std::wstring candidateName = candidates.front().filename().native();
            constexpr std::wstring_view CandidateMarker = L".ant-candidate.";
            const std::size_t marker = candidateName.rfind(CandidateMarker);
            REQUIRE(marker != std::wstring::npos);
            const std::wstring operationText =
                candidateName.substr(marker + CandidateMarker.size());
            const std::filesystem::path missingRecord = directory /
                (target.filename().native() + L".ant-replace." + operationText +
                 L".record");
            const PathState targetBeforeRestart = capturePathState(target);
            const PathState candidateBeforeRestart =
                capturePathState(candidates.front());
            for (std::size_t restart = 0; restart < 2; ++restart)
            {
                const HelperRunResult noRecord = RunStorageHelper({
                    L"recover-record",
                    missingRecord.native(),
                });
                INFO(noRecord.m_Output);
                CHECK(noRecord.m_ExitCode != EXIT_SUCCESS);
                CHECK(noRecord.m_Output.find("\"outcome\":\"NotCommitted\"") !=
                      std::string::npos);
                CHECK(capturePathState(target) == targetBeforeRestart);
                CHECK(capturePathState(candidates.front()) ==
                      candidateBeforeRestart);
                CHECK_FALSE(std::filesystem::exists(missingRecord));
            }
            continue;
        }

        REQUIRE(records.size() == 1);
        const std::filesystem::path recordPath = records.front();
        AuthorizationCapture recordCapture;
        Ant::IO::AtomicPathAuthorizationResult authorizedRecord = AuthorizeTestPath(
            recordPath,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            recordCapture);
        REQUIRE(authorizedRecord.HasValue());
        Ant::IO::AtomicRecordInspectionResult inspectedRecord =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(authorizedRecord.GetValue()));
        REQUIRE(inspectedRecord.HasValue());
        const Ant::IO::AtomicFileEvidence operationEvidence =
            inspectedRecord.GetValue().GetEvidence();
        inspectedRecord.GetValue().Reset();

        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            recordPath.native(),
        });
        INFO(recovered.m_Output);
        if (checkpoint.m_ExpectedRecovery.has_value())
        {
            REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
            const std::string expected =
                *checkpoint.m_ExpectedRecovery == Ant::IO::AtomicFileOutcome::Committed
                ? "\"outcome\":\"Committed\""
                : "\"outcome\":\"NotCommitted\"";
            CHECK(recovered.m_Output.find(expected) != std::string::npos);
        }
        else
        {
            CHECK(recovered.m_Output.find("\"outcome\":") != std::string::npos);
        }

        const std::string finalBytes = ReadWholeFile(target);
        CHECK((finalBytes == "baseline" || finalBytes == "candidate"));
        if (checkpoint.m_ExpectedRecovery == Ant::IO::AtomicFileOutcome::NotCommitted)
        {
            CHECK(finalBytes == "baseline");
            CHECK(ReadNativeFileIdentity(target) == baselineIdentity);
        }
        if (checkpoint.m_ExpectedRecovery == Ant::IO::AtomicFileOutcome::Committed)
        {
            CHECK(finalBytes == "candidate");
        }

        const std::array<std::filesystem::path, 4> evidencePaths = {
            target,
            operationEvidence.m_CandidatePath,
            operationEvidence.m_BackupPath,
            recordPath,
        };
        std::array<PathState, evidencePaths.size()> beforeSecondRestart;
        for (std::size_t index = 0; index < evidencePaths.size(); ++index)
        {
            beforeSecondRestart[index] = capturePathState(evidencePaths[index]);
        }
        const HelperRunResult secondRestart = RunStorageHelper({
            L"recover-record",
            recordPath.native(),
        });
        INFO(secondRestart.m_Output);
        if (beforeSecondRestart.back().m_bPresent)
        {
            CHECK(secondRestart.m_Output.find("\"outcome\":") !=
                  std::string::npos);
        }
        else
        {
            CHECK(secondRestart.m_ExitCode != EXIT_SUCCESS);
            CHECK(secondRestart.m_Output.find("\"outcome\":\"NotCommitted\"") !=
                  std::string::npos);
        }
        for (std::size_t index = 0; index < evidencePaths.size(); ++index)
        {
            CHECK(capturePathState(evidencePaths[index]) ==
                  beforeSecondRestart[index]);
        }
    }
}

TEST_CASE("Atomic authorized restart covers baseline restore foreign state and install absence matrix", "[Core][IO][AtomicFileWriter][Authorization][Reconcile][Matrix][Process]")
{
    struct KilledOperation final
    {
        std::filesystem::path m_Target;
        std::filesystem::path m_Record;
        Ant::IO::AtomicFileEvidence m_Evidence;
        std::optional<Ant::IO::FileIdentity> m_BaselineIdentity;
    };

    ScopedAtomicFileDirectory root;
    std::size_t fixtureIndex = 0;
    auto createKilled = [&](Ant::IO::AtomicFileOperation operation) {
        const std::filesystem::path directory =
            root.GetPath() / ("matrix-" + std::to_string(fixtureIndex++));
        std::filesystem::create_directories(directory);
        KilledOperation killed;
        killed.m_Target = directory / "Matrix.scene";
        if (operation == Ant::IO::AtomicFileOperation::ReplaceExisting)
        {
            WriteWholeFile(killed.m_Target, "matrix-baseline");
            killed.m_BaselineIdentity = ReadNativeFileIdentity(killed.m_Target);
        }
        const std::filesystem::path ready = directory / "ready.marker";
        const std::filesystem::path release = directory / "release.marker";
        const std::vector<std::wstring> arguments = {
            L"atomic-write",
            operation == Ant::IO::AtomicFileOperation::ReplaceExisting
                ? L"replace"
                : L"install",
            killed.m_Target.native(),
            directory.native(),
            L"matrix-candidate",
            L"finalrevalidate",
            ready.native(),
            release.native(),
            L"30000",
        };
        HelperChildProcess writer = HelperChildProcess::Start(arguments);
        REQUIRE(WaitForMarker(ready));
        REQUIRE(writer.Terminate());
        REQUIRE(writer.GetExitCode() == 197u);
        std::vector<std::filesystem::path> records =
            FindPathsContaining(directory, L".ant-replace.");
        records.erase(
            std::remove_if(
                records.begin(),
                records.end(),
                [](const std::filesystem::path& path) {
                    return path.extension() != ".record";
                }),
            records.end());
        REQUIRE(records.size() == 1);
        killed.m_Record = records.front();
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            killed.m_Record,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            capture);
        REQUIRE(authorized.HasValue());
        Ant::IO::AtomicRecordInspectionResult inspected =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(authorized.GetValue()));
        REQUIRE(inspected.HasValue());
        killed.m_Evidence = inspected.GetValue().GetEvidence();
        inspected.GetValue().Reset();
        return killed;
    };

    SECTION("absent target with exact backup and candidate restores the baseline")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::ReplaceExisting);
        REQUIRE(killed.m_BaselineIdentity.has_value());
        REQUIRE(::DeleteFileW(killed.m_Target.c_str()) != 0);
        REQUIRE_FALSE(std::filesystem::exists(killed.m_Target));
        REQUIRE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"NotCommitted\"") != std::string::npos);
        CHECK(ReadWholeFile(killed.m_Target) == "matrix-baseline");
        CHECK(ReadNativeFileIdentity(killed.m_Target) == *killed.m_BaselineIdentity);
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_BackupPath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Record));
    }

    SECTION("torn record tail is truncated before fresh reconciliation appends its outcome")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::ReplaceExisting);
        REQUIRE(killed.m_BaselineIdentity.has_value());
        const std::string stableRecord = ReadWholeFile(killed.m_Record);
        {
            std::ofstream append(killed.m_Record, std::ios::binary | std::ios::app);
            append.write("AFR", 3);
            append.close();
            REQUIRE(append.good());
        }
        REQUIRE(ReadWholeFile(killed.m_Record).size() == stableRecord.size() + 3u);

        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"NotCommitted\"") !=
              std::string::npos);
        CHECK(ReadWholeFile(killed.m_Target) == "matrix-baseline");
        CHECK(ReadNativeFileIdentity(killed.m_Target) == *killed.m_BaselineIdentity);
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Record));
    }

    SECTION("baseline restore persists recovery intent before namespace mutation")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::ReplaceExisting);
        REQUIRE(killed.m_BaselineIdentity.has_value());
        REQUIRE(::DeleteFileW(killed.m_Target.c_str()) != 0);
        REQUIRE_FALSE(std::filesystem::exists(killed.m_Target));
        const std::string recordBeforeIntent = ReadWholeFile(killed.m_Record);

        AuthorizationCapture recordCapture;
        Ant::IO::AtomicPathAuthorizationResult authorizedRecord = AuthorizeTestPath(
            killed.m_Record,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            recordCapture,
            Ant::IO::AtomicFileTestFault::ReconcileAfterRecoveryIntent);
        REQUIRE(authorizedRecord.HasValue());
        Ant::IO::AtomicRecordInspectionResult inspected =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(authorizedRecord.GetValue()));
        REQUIRE(inspected.HasValue());
        Ant::IO::InspectedAtomicRecordManifest manifest =
            std::move(inspected.GetValue());
        const std::array<std::pair<Ant::IO::AtomicPathRole, std::filesystem::path>, 3>
            rolePaths = {{
                {Ant::IO::AtomicPathRole::Target, killed.m_Target},
                {Ant::IO::AtomicPathRole::Candidate,
                 killed.m_Evidence.m_CandidatePath},
                {Ant::IO::AtomicPathRole::Backup, killed.m_Evidence.m_BackupPath},
            }};
        std::array<AuthorizationCapture, rolePaths.size()> roleCaptures;
        std::vector<Ant::IO::AuthorizedAtomicPath> roles;
        roles.reserve(rolePaths.size());
        for (std::size_t index = 0; index < rolePaths.size(); ++index)
        {
            const auto& [role, path] = rolePaths[index];
            const Ant::IO::AtomicPathExpectedState expected =
                std::filesystem::exists(path)
                ? Ant::IO::AtomicPathExpectedState::ExistingRegularFile
                : Ant::IO::AtomicPathExpectedState::AbsentLeaf;
            Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
                path,
                role,
                expected,
                Ant::IO::AtomicPathPurpose::ReconcileParticipant,
                roleCaptures[index]);
            REQUIRE(authorized.HasValue());
            roles.emplace_back(std::move(authorized.GetValue()));
        }
        Ant::IO::AtomicReconcileAuthorizationResult bound =
            Ant::IO::AtomicFileWriter::BindAuthorizedReconcile(
                std::move(manifest),
                std::move(roles));
        REQUIRE(bound.HasValue());
        const Ant::IO::AtomicFileResult interruptedRestore =
            Ant::IO::AtomicFileWriter::ReconcileAuthorized(
                std::move(bound.GetValue()));
        CHECK(interruptedRestore.m_Outcome ==
              Ant::IO::AtomicFileOutcome::Indeterminate);
        CHECK_FALSE(std::filesystem::exists(killed.m_Target));
        CHECK(std::filesystem::exists(killed.m_Evidence.m_BackupPath));
        CHECK(ReadWholeFile(killed.m_Evidence.m_BackupPath) == "matrix-baseline");
        CHECK(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        const std::string recordAfterIntent = ReadWholeFile(killed.m_Record);
        CHECK(recordAfterIntent.size() > recordBeforeIntent.size());

        AuthorizationCapture intentCapture;
        Ant::IO::AtomicPathAuthorizationResult intentRecord = AuthorizeTestPath(
            killed.m_Record,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            intentCapture);
        REQUIRE(intentRecord.HasValue());
        Ant::IO::AtomicRecordInspectionResult intentInspection =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(intentRecord.GetValue()));
        REQUIRE(intentInspection.HasValue());
        Ant::IO::AtomicRecordManifestProjectionResult intentProjection =
            intentInspection.GetValue().CopyDetachedProjection();
        REQUIRE(intentProjection.HasValue());
        CHECK(intentProjection.GetValue().GetObservedOutcome() ==
              Ant::IO::AtomicFileOutcome::Indeterminate);
        CHECK(intentProjection.GetValue().GetLastCompletePhase() ==
              Ant::IO::AtomicFilePhase::Reconcile);
        intentInspection.GetValue().Reset();

        const HelperRunResult resumed = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(resumed.m_Output);
        REQUIRE(resumed.m_ExitCode == EXIT_SUCCESS);
        CHECK(resumed.m_Output.find("\"outcome\":\"NotCommitted\"") !=
              std::string::npos);
        CHECK(ReadWholeFile(killed.m_Target) == "matrix-baseline");
        CHECK(ReadNativeFileIdentity(killed.m_Target) == *killed.m_BaselineIdentity);
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_BackupPath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Record));

        const Ant::IO::FileIdentity restoredIdentity =
            ReadNativeFileIdentity(killed.m_Target);
        const HelperRunResult secondRestart = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(secondRestart.m_Output);
        CHECK(secondRestart.m_ExitCode != EXIT_SUCCESS);
        CHECK(ReadWholeFile(killed.m_Target) == "matrix-baseline");
        CHECK(ReadNativeFileIdentity(killed.m_Target) == restoredIdentity);
    }

    SECTION("baseline restore allocation failure after rename is restartable")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::ReplaceExisting);
        REQUIRE(killed.m_BaselineIdentity.has_value());
        REQUIRE(::DeleteFileW(killed.m_Target.c_str()) != 0);
        REQUIRE_FALSE(std::filesystem::exists(killed.m_Target));

        AuthorizationCapture recordCapture;
        Ant::IO::AtomicPathAuthorizationResult authorizedRecord = AuthorizeTestPath(
            killed.m_Record,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            recordCapture,
            Ant::IO::AtomicFileTestFault::PostRecoveryRestoreResourceExhausted);
        REQUIRE(authorizedRecord.HasValue());
        Ant::IO::AtomicRecordInspectionResult inspected =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(authorizedRecord.GetValue()));
        REQUIRE(inspected.HasValue());
        Ant::IO::InspectedAtomicRecordManifest manifest =
            std::move(inspected.GetValue());
        const std::array<std::pair<Ant::IO::AtomicPathRole, std::filesystem::path>, 3>
            rolePaths = {{
                {Ant::IO::AtomicPathRole::Target, killed.m_Target},
                {Ant::IO::AtomicPathRole::Candidate,
                 killed.m_Evidence.m_CandidatePath},
                {Ant::IO::AtomicPathRole::Backup,
                 killed.m_Evidence.m_BackupPath},
            }};
        std::array<AuthorizationCapture, rolePaths.size()> roleCaptures;
        std::vector<Ant::IO::AuthorizedAtomicPath> roles;
        roles.reserve(rolePaths.size());
        for (std::size_t index = 0; index < rolePaths.size(); ++index)
        {
            const auto& [role, path] = rolePaths[index];
            const Ant::IO::AtomicPathExpectedState expected =
                std::filesystem::exists(path)
                ? Ant::IO::AtomicPathExpectedState::ExistingRegularFile
                : Ant::IO::AtomicPathExpectedState::AbsentLeaf;
            Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
                path,
                role,
                expected,
                Ant::IO::AtomicPathPurpose::ReconcileParticipant,
                roleCaptures[index]);
            REQUIRE(authorized.HasValue());
            roles.emplace_back(std::move(authorized.GetValue()));
        }
        Ant::IO::AtomicReconcileAuthorizationResult bound =
            Ant::IO::AtomicFileWriter::BindAuthorizedReconcile(
                std::move(manifest),
                std::move(roles));
        REQUIRE(bound.HasValue());

        std::optional<Ant::IO::AtomicFileResult> interruptedRestore;
        bool bAllocationEscaped = false;
        try
        {
            interruptedRestore.emplace(
                Ant::IO::AtomicFileWriter::ReconcileAuthorized(
                    std::move(bound.GetValue())));
        }
        catch (const std::bad_alloc&)
        {
            bAllocationEscaped = true;
        }
        CHECK(ReadWholeFile(killed.m_Target) == "matrix-baseline");
        CHECK_FALSE(bAllocationEscaped);
        REQUIRE(interruptedRestore.has_value());
        CHECK(interruptedRestore->m_Outcome ==
              Ant::IO::AtomicFileOutcome::Indeterminate);
        CHECK(interruptedRestore->m_Error ==
              Ant::IO::AtomicFileError::ResourceExhausted);
        CHECK(ReadNativeFileIdentity(killed.m_Target) ==
              *killed.m_BaselineIdentity);
        CHECK(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_BackupPath));
        CHECK(std::filesystem::exists(killed.m_Record));

        const HelperRunResult resumed = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(resumed.m_Output);
        REQUIRE(resumed.m_ExitCode == EXIT_SUCCESS);
        CHECK(resumed.m_Output.find("\"outcome\":\"NotCommitted\"") !=
              std::string::npos);
        CHECK(ReadWholeFile(killed.m_Target) == "matrix-baseline");
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Record));

        const Ant::IO::FileIdentity restoredIdentity =
            ReadNativeFileIdentity(killed.m_Target);
        const HelperRunResult secondRestart = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(secondRestart.m_Output);
        CHECK(secondRestart.m_ExitCode != EXIT_SUCCESS);
        CHECK(ReadWholeFile(killed.m_Target) == "matrix-baseline");
        CHECK(ReadNativeFileIdentity(killed.m_Target) == restoredIdentity);
    }

    SECTION("foreign target without authoritative match is stable indeterminate")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::ReplaceExisting);
        const std::filesystem::path movedBaseline =
            killed.m_Target.parent_path() / "moved-baseline.scene";
        REQUIRE(::MoveFileExW(killed.m_Target.c_str(), movedBaseline.c_str(), 0) != 0);
        WriteWholeFile(killed.m_Target, "foreign-target");
        const Ant::IO::FileIdentity foreignIdentity = ReadNativeFileIdentity(killed.m_Target);
        const std::string recordBefore = ReadWholeFile(killed.m_Record);
        for (std::size_t restart = 0; restart < 2; ++restart)
        {
            const HelperRunResult recovered = RunStorageHelper({
                L"recover-record",
                killed.m_Record.native(),
            });
            INFO(recovered.m_Output);
            CHECK(recovered.m_ExitCode != EXIT_SUCCESS);
            CHECK(recovered.m_Output.find("\"outcome\":\"Indeterminate\"") != std::string::npos);
            CHECK(ReadWholeFile(killed.m_Target) == "foreign-target");
            CHECK(ReadNativeFileIdentity(killed.m_Target) == foreignIdentity);
            CHECK(ReadWholeFile(movedBaseline) == "matrix-baseline");
            CHECK(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
            CHECK(ReadWholeFile(killed.m_Record) == recordBefore);
        }
    }

    SECTION("absent install target with exact candidate is proven not committed")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::InstallIfAbsent);
        REQUIRE_FALSE(std::filesystem::exists(killed.m_Target));
        REQUIRE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"NotCommitted\"") != std::string::npos);
        CHECK_FALSE(std::filesystem::exists(killed.m_Target));
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Record));
    }

    SECTION("foreign install target is conflict and remains byte-for-byte authoritative")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::InstallIfAbsent);
        WriteWholeFile(killed.m_Target, "foreign-install-winner");
        const Ant::IO::FileIdentity foreignIdentity = ReadNativeFileIdentity(killed.m_Target);
        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(recovered.m_Output);
        REQUIRE(recovered.m_ExitCode == EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"NotCommitted\"") != std::string::npos);
        CHECK(recovered.m_Output.find("\"error\":\"Conflict\"") != std::string::npos);
        CHECK(ReadWholeFile(killed.m_Target) == "foreign-install-winner");
        CHECK(ReadNativeFileIdentity(killed.m_Target) == foreignIdentity);
        CHECK_FALSE(std::filesystem::exists(killed.m_Evidence.m_CandidatePath));
        CHECK_FALSE(std::filesystem::exists(killed.m_Record));
    }

    SECTION("missing install candidate without a durable outcome remains indeterminate")
    {
        KilledOperation killed = createKilled(Ant::IO::AtomicFileOperation::InstallIfAbsent);
        REQUIRE(::DeleteFileW(killed.m_Evidence.m_CandidatePath.c_str()) != 0);
        const std::string recordBefore = ReadWholeFile(killed.m_Record);
        const HelperRunResult recovered = RunStorageHelper({
            L"recover-record",
            killed.m_Record.native(),
        });
        INFO(recovered.m_Output);
        CHECK(recovered.m_ExitCode != EXIT_SUCCESS);
        CHECK(recovered.m_Output.find("\"outcome\":\"Indeterminate\"") != std::string::npos);
        CHECK_FALSE(std::filesystem::exists(killed.m_Target));
        CHECK(ReadWholeFile(killed.m_Record) == recordBefore);
    }
}

TEST_CASE("Atomic record inspection enforces fixed limits before trusting embedded paths", "[Core][IO][AtomicFileWriter][Authorization][RecordLimits]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "RecordLimits.scene";
    WriteWholeFile(target, "baseline");
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFilePrepareResult preparedResult =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(preparedResult.HasValue());
    Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());
    const std::filesystem::path preparedRecordPath =
        prepared.GetEvidence().m_RecordPath;
    const std::string validRecord = ReadWholeFile(preparedRecordPath);
    const std::filesystem::path recordPath =
        directory.GetPath() / "UntrustedInspection.record";

    auto inspectBytes = [&](std::string bytes) {
        WriteWholeFile(recordPath, bytes);
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            recordPath,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            capture);
        REQUIRE(authorized.HasValue());
        REQUIRE(capture.m_CallCount == 1);
        return Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    };

    SECTION("checksum-valid header plus oversized total record")
    {
        std::string oversized = validRecord;
        oversized.resize(512u * 1024u + 1u, '\0');
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspectBytes(std::move(oversized));
        REQUIRE_FALSE(inspected.HasValue());
        CHECK(inspected.GetError().m_Error ==
              Ant::IO::AtomicFileError::RecordLimitsExceeded);
    }

    SECTION("sixty-five complete checksummed frames")
    {
        std::string tooManyFrames = validRecord;
        const std::string frame = MakeAtomicOutcomeFrame();
        for (std::size_t index = 0; index < 65; ++index)
        {
            tooManyFrames += frame;
        }
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspectBytes(std::move(tooManyFrames));
        REQUIRE_FALSE(inspected.HasValue());
        CHECK(inspected.GetError().m_Error ==
              Ant::IO::AtomicFileError::RecordLimitsExceeded);
    }

    SECTION("declared ResourceExhausted outcome frame is part of the valid enum range")
    {
        std::string resourceFrame = validRecord;
        resourceFrame += MakeAtomicOutcomeFrame(
            Ant::IO::AtomicFileError::ResourceExhausted);
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspectBytes(std::move(resourceFrame));
        REQUIRE(inspected.HasValue());
        Ant::IO::AtomicRecordManifestProjectionResult projection =
            inspected.GetValue().CopyDetachedProjection();
        REQUIRE(projection.HasValue());
        CHECK(projection.GetValue().GetObservedOutcome() ==
              Ant::IO::AtomicFileOutcome::NotCommitted);
    }

    SECTION("absent snapshot rejects nonzero identity and content tuples")
    {
        const std::filesystem::path absentTarget =
            directory.GetPath() / "AbsentSnapshot.scene";
        Ant::IO::AtomicFileRequest installRequest;
        installRequest.m_TargetPath = absentTarget;
        installRequest.m_RecordDirectory = directory.GetPath();
        installRequest.m_Content = "install-candidate";
        installRequest.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
        installRequest.m_Validator =
            [](std::string_view) { return Ant::Status::Success(); };
        Ant::IO::AtomicFilePrepareResult installPrepared =
            Ant::IO::AtomicFileWriter::Prepare(installRequest);
        REQUIRE(installPrepared.HasValue());
        const std::string installRecord = ReadWholeFile(
            installPrepared.GetValue().GetEvidence().m_RecordPath);
        const std::size_t snapshot =
            AtomicRecordBaselineSnapshotOffset(installRecord);
        REQUIRE(snapshot < installRecord.size());
        REQUIRE(installRecord[snapshot] == '\0');
        const std::uint32_t pathLength = ReadLittleUint32(installRecord, snapshot + 1u);
        const std::size_t volume = snapshot + 1u + 4u + pathLength;
        const std::size_t fileIdentity = volume + 16u + 16u;
        const std::size_t contentByteCount = fileIdentity + 16u;
        const std::size_t contentSha = contentByteCount + 8u;
        REQUIRE(contentSha + 32u <= installRecord.size());

        std::string nonzeroIdentity = installRecord;
        nonzeroIdentity[fileIdentity] = '\1';
        RechecksumAtomicRecordHeader(nonzeroIdentity);
        Ant::IO::AtomicRecordInspectionResult identityResult =
            inspectBytes(std::move(nonzeroIdentity));
        REQUIRE_FALSE(identityResult.HasValue());
        CHECK(identityResult.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        std::string nonzeroContent = installRecord;
        nonzeroContent[contentSha] = '\1';
        RechecksumAtomicRecordHeader(nonzeroContent);
        Ant::IO::AtomicRecordInspectionResult contentResult =
            inspectBytes(std::move(nonzeroContent));
        REQUIRE_FALSE(contentResult.HasValue());
        CHECK(contentResult.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);
    }

    SECTION("operation and snapshot presence semantics are checksum protected")
    {
        std::string replaceWithoutBaseline = validRecord;
        MakeAtomicRecordSnapshotAbsent(
            replaceWithoutBaseline,
            AtomicRecordBaselineSnapshotOffset(replaceWithoutBaseline));
        Ant::IO::AtomicRecordInspectionResult missingBaseline =
            inspectBytes(std::move(replaceWithoutBaseline));
        REQUIRE_FALSE(missingBaseline.HasValue());
        CHECK(missingBaseline.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        std::string installWithBaseline = validRecord;
        constexpr std::size_t OperationOffset = 16u + 16u;
        installWithBaseline[OperationOffset] = static_cast<char>(
            Ant::IO::AtomicFileOperation::InstallIfAbsent);
        RechecksumAtomicRecordHeader(installWithBaseline);
        Ant::IO::AtomicRecordInspectionResult unexpectedBaseline =
            inspectBytes(std::move(installWithBaseline));
        REQUIRE_FALSE(unexpectedBaseline.HasValue());
        CHECK(unexpectedBaseline.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        std::string missingCandidate = validRecord;
        MakeAtomicRecordSnapshotAbsent(
            missingCandidate,
            AtomicRecordCandidateSnapshotOffset(missingCandidate));
        Ant::IO::AtomicRecordInspectionResult absentCandidate =
            inspectBytes(std::move(missingCandidate));
        REQUIRE_FALSE(absentCandidate.HasValue());
        CHECK(absentCandidate.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);
    }

    SECTION("snapshot canonical paths must agree with their participant roles")
    {
        std::string mismatchedBaseline = ReplaceAtomicRecordSnapshotPath(
            validRecord,
            AtomicRecordBaselineSnapshotOffset(validRecord),
            "embedded-but-not-target.scene");
        Ant::IO::AtomicRecordInspectionResult baseline =
            inspectBytes(std::move(mismatchedBaseline));
        REQUIRE_FALSE(baseline.HasValue());
        CHECK(baseline.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        std::string mismatchedCandidate = ReplaceAtomicRecordSnapshotPath(
            validRecord,
            AtomicRecordCandidateSnapshotOffset(validRecord),
            "embedded-but-not-candidate.scene");
        Ant::IO::AtomicRecordInspectionResult candidate =
            inspectBytes(std::move(mismatchedCandidate));
        REQUIRE_FALSE(candidate.HasValue());
        CHECK(candidate.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);
    }

    SECTION("complete outcome frames reject combinations the writer never emits")
    {
        const auto inspectFrame = [&](Ant::IO::AtomicFileError error,
                                      Ant::IO::AtomicFilePhase phase,
                                      Ant::IO::AtomicFileOutcome outcome) {
            std::string record = validRecord;
            record += MakeAtomicOutcomeFrame(error, phase, outcome);
            return inspectBytes(std::move(record));
        };

        Ant::IO::AtomicRecordInspectionResult wrongPhase = inspectFrame(
            Ant::IO::AtomicFileError::IoFailure,
            Ant::IO::AtomicFilePhase::NamespaceReplace,
            Ant::IO::AtomicFileOutcome::NotCommitted);
        REQUIRE_FALSE(wrongPhase.HasValue());
        CHECK(wrongPhase.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        Ant::IO::AtomicRecordInspectionResult committedError = inspectFrame(
            Ant::IO::AtomicFileError::IoFailure,
            Ant::IO::AtomicFilePhase::PersistObservedOutcome,
            Ant::IO::AtomicFileOutcome::Committed);
        REQUIRE_FALSE(committedError.HasValue());
        CHECK(committedError.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        Ant::IO::AtomicRecordInspectionResult missingFailure = inspectFrame(
            Ant::IO::AtomicFileError::None,
            Ant::IO::AtomicFilePhase::PersistObservedOutcome,
            Ant::IO::AtomicFileOutcome::NotCommitted);
        REQUIRE_FALSE(missingFailure.HasValue());
        CHECK(missingFailure.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        Ant::IO::AtomicRecordInspectionResult invalidRecoveryIntent = inspectFrame(
            Ant::IO::AtomicFileError::IoFailure,
            Ant::IO::AtomicFilePhase::Reconcile,
            Ant::IO::AtomicFileOutcome::Indeterminate);
        REQUIRE_FALSE(invalidRecoveryIntent.HasValue());
        CHECK(invalidRecoveryIntent.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);

        std::string installRecoveryIntent = validRecord;
        constexpr std::size_t OperationOffset = 16u + 16u;
        installRecoveryIntent[OperationOffset] = static_cast<char>(
            Ant::IO::AtomicFileOperation::InstallIfAbsent);
        MakeAtomicRecordSnapshotAbsent(
            installRecoveryIntent,
            AtomicRecordBaselineSnapshotOffset(installRecoveryIntent));
        installRecoveryIntent += MakeAtomicOutcomeFrame(
            Ant::IO::AtomicFileError::None,
            Ant::IO::AtomicFilePhase::Reconcile,
            Ant::IO::AtomicFileOutcome::Indeterminate);
        Ant::IO::AtomicRecordInspectionResult installIntent =
            inspectBytes(std::move(installRecoveryIntent));
        REQUIRE_FALSE(installIntent.HasValue());
        CHECK(installIntent.GetError().m_Error ==
              Ant::IO::AtomicFileError::CorruptRecoveryRecord);
    }

    SECTION("writer-emitted complete outcome combinations remain accepted")
    {
        const std::array<std::string, 3> frames = {
            MakeAtomicOutcomeFrame(
                Ant::IO::AtomicFileError::None,
                Ant::IO::AtomicFilePhase::PersistObservedOutcome,
                Ant::IO::AtomicFileOutcome::Committed,
                ERROR_GEN_FAILURE),
            MakeAtomicOutcomeFrame(
                Ant::IO::AtomicFileError::IoFailure,
                Ant::IO::AtomicFilePhase::PersistObservedOutcome,
                Ant::IO::AtomicFileOutcome::Indeterminate),
            MakeAtomicOutcomeFrame(
                Ant::IO::AtomicFileError::None,
                Ant::IO::AtomicFilePhase::Reconcile,
                Ant::IO::AtomicFileOutcome::Indeterminate),
        };
        for (const std::string& frame : frames)
        {
            Ant::IO::AtomicRecordInspectionResult inspected =
                inspectBytes(validRecord + frame);
            const std::string inspectionReason = inspected.HasValue()
                ? std::string{}
                : inspected.GetError().m_Reason;
            INFO(inspectionReason);
            REQUIRE(inspected.HasValue());
        }
    }

    SECTION("one serialized path exceeds sixty-four KiB")
    {
        const std::string longPath(64u * 1024u + 1u, 'p');
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspectBytes(ReplaceFirstAtomicRecordPath(validRecord, longPath));
        REQUIRE_FALSE(inspected.HasValue());
        CHECK(inspected.GetError().m_Error ==
              Ant::IO::AtomicFileError::RecordLimitsExceeded);
    }

    SECTION("role count and unknown role are bounded before path traversal")
    {
        std::string tooManyRoles = validRecord;
        const std::size_t roleCountOffset =
            AtomicRecordRoleCountOffset(tooManyRoles);
        WriteLittleUint32(tooManyRoles, roleCountOffset, 5);
        RechecksumAtomicRecordHeader(tooManyRoles);
        Ant::IO::AtomicRecordInspectionResult roleCount =
            inspectBytes(std::move(tooManyRoles));
        REQUIRE_FALSE(roleCount.HasValue());
        CHECK(roleCount.GetError().m_Error ==
              Ant::IO::AtomicFileError::RecordLimitsExceeded);

        std::string unknownRole = validRecord;
        unknownRole[AtomicRecordRoleCountOffset(unknownRole) + 4u] = '\xff';
        RechecksumAtomicRecordHeader(unknownRole);
        Ant::IO::AtomicRecordInspectionResult unknown =
            inspectBytes(std::move(unknownRole));
        REQUIRE_FALSE(unknown.HasValue());
        CHECK(unknown.GetError().m_Error ==
              Ant::IO::AtomicFileError::RecordLimitsExceeded);
    }

    SECTION("declared length arithmetic overflow fails as a limit")
    {
        std::string overflow = validRecord;
        WriteLittleUint32(overflow, 12, std::numeric_limits<std::uint32_t>::max());
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspectBytes(std::move(overflow));
        REQUIRE_FALSE(inspected.HasValue());
        CHECK(inspected.GetError().m_Error ==
              Ant::IO::AtomicFileError::RecordLimitsExceeded);
    }

    SECTION("a torn tail after a complete prefix is ignored")
    {
        std::string tornTail = validRecord;
        tornTail += "AFR";
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspectBytes(std::move(tornTail));
        REQUIRE(inspected.HasValue());
        CHECK(inspected.GetValue().GetOperationId() ==
              prepared.GetEvidence().m_OperationId);
    }
}

TEST_CASE("Atomic detached projection is stable owned evidence after every scan handle resets", "[Core][IO][AtomicFileWriter][Authorization][Projection]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "Projected.scene";
    WriteWholeFile(target, "projection-baseline");
    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "projection-candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult interrupted =
        Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(interrupted.m_Result.IsCommitted());
    const Ant::IO::AtomicFileEvidence evidence = interrupted.m_Result.m_Evidence;
    const std::string stableRecordBytes = ReadWholeFile(evidence.m_RecordPath);

    AuthorizationCapture recordCapture;
    Ant::IO::AtomicPathAuthorizationResult authorizedRecord = AuthorizeTestPath(
        evidence.m_RecordPath,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        recordCapture);
    REQUIRE(authorizedRecord.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspectedResult =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorizedRecord.GetValue()));
    REQUIRE(inspectedResult.HasValue());
    Ant::IO::InspectedAtomicRecordManifest manifest =
        std::move(inspectedResult.GetValue());
    Ant::IO::AtomicRecordManifestProjectionResult projectionResult =
        manifest.CopyDetachedProjection();
    REQUIRE(projectionResult.HasValue());
    Ant::IO::AtomicRecordManifestProjection projection =
        std::move(projectionResult.GetValue());
    REQUIRE(projection.IsValid());
    CHECK(manifest.IsValid());
    CHECK(projection.GetOperationId() == evidence.m_OperationId);
    CHECK(projection.GetOperation() == Ant::IO::AtomicFileOperation::ReplaceExisting);
    CHECK(projection.GetLastCompletePhase() ==
          Ant::IO::AtomicFilePhase::PersistObservedOutcome);
    CHECK(projection.GetCompleteFrameCount() == 1);
    REQUIRE(projection.GetObservedOutcome().has_value());
    CHECK(*projection.GetObservedOutcome() == Ant::IO::AtomicFileOutcome::Committed);
    CHECK(projection.GetRecordVolumeIdentity() ==
          manifest.GetRecordSnapshot().m_Volume);
    CHECK(projection.GetRecordFileIdentity() == manifest.GetRecordSnapshot().m_File);
    CHECK(projection.GetRecordSnapshotContent() ==
          manifest.GetRecordSnapshot().m_Content);

    const std::span<const std::uint8_t> stable = projection.GetStablePrefixBytes();
    REQUIRE(stable.size() == stableRecordBytes.size());
    CHECK(std::equal(
        stable.begin(),
        stable.end(),
        reinterpret_cast<const std::uint8_t*>(stableRecordBytes.data())));
    CHECK(projection.GetCompletePrefixEvidence() ==
          Ant::IO::AtomicFileWriter::ComputeFingerprint(stableRecordBytes));

    const std::span<const Ant::IO::AtomicRecordRoleProjection> roles =
        projection.GetRoles();
    REQUIRE(roles.size() == 4);
    CHECK(roles[0].m_Role == Ant::IO::AtomicPathRole::Record);
    CHECK(roles[0].m_EvidenceRelation ==
          Ant::IO::AtomicRecordRoleEvidenceRelation::InspectedRecord);
    CHECK(roles[0].m_bHasClaimedSnapshot);
    CHECK(roles[0].m_ClaimedFile == manifest.GetRecordSnapshot().m_File);
    CHECK(roles[1].m_Role == Ant::IO::AtomicPathRole::Target);
    CHECK(roles[1].m_EvidenceRelation ==
          Ant::IO::AtomicRecordRoleEvidenceRelation::BaselineTarget);
    CHECK(roles[1].m_ClaimedFile == evidence.m_Baseline.m_File);
    CHECK(roles[2].m_Role == Ant::IO::AtomicPathRole::Candidate);
    CHECK(roles[2].m_EvidenceRelation ==
          Ant::IO::AtomicRecordRoleEvidenceRelation::CandidateObject);
    CHECK(roles[2].m_ClaimedContent == evidence.m_Candidate.m_Content);
    CHECK(roles[3].m_Role == Ant::IO::AtomicPathRole::Backup);
    CHECK(roles[3].m_EvidenceRelation ==
          Ant::IO::AtomicRecordRoleEvidenceRelation::BackupExpectedBaseline);
    CHECK(roles[3].m_ClaimedFile == evidence.m_Baseline.m_File);

    Ant::IO::AtomicRecordManifestProjection copied = projection;
    const std::vector<std::uint8_t> copiedStable(
        copied.GetStablePrefixBytes().begin(),
        copied.GetStablePrefixBytes().end());
    CHECK(::DeleteFileW(evidence.m_RecordPath.c_str()) == 0);
    CHECK(::GetLastError() == ERROR_SHARING_VIOLATION);
    manifest.Reset();
    CHECK_FALSE(manifest.IsValid());
    manifest.Reset();
    REQUIRE(::DeleteFileW(evidence.m_RecordPath.c_str()) != 0);
    CHECK_FALSE(std::filesystem::exists(evidence.m_RecordPath));
    CHECK(std::equal(
        copied.GetStablePrefixBytes().begin(),
        copied.GetStablePrefixBytes().end(),
        copiedStable.begin(),
        copiedStable.end()));

    Ant::IO::AtomicRecordManifestProjection moved = std::move(copied);
    CHECK(moved.IsValid());
    CHECK_FALSE(copied.IsValid());
    CHECK(copied.GetOperationId().IsZero());
    CHECK(copied.GetOperation() == Ant::IO::AtomicFileOperation::ReplaceExisting);
    CHECK(copied.GetLastCompletePhase() == Ant::IO::AtomicFilePhase::ProbeBackend);
    CHECK(copied.GetCompleteFrameCount() == 0);
    CHECK_FALSE(copied.GetObservedOutcome().has_value());
    CHECK(copied.GetRoles().empty());
    CHECK(copied.GetStablePrefixBytes().empty());

    const std::filesystem::path resetPath = directory.GetPath() / "Reset.scene";
    WriteWholeFile(resetPath, "reset-lock");
    AuthorizationCapture resetCapture;
    Ant::IO::AtomicPathAuthorizationResult resetAuthorized = AuthorizeTestPath(
        resetPath,
        Ant::IO::AtomicPathRole::Target,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::ExactObjectRemoval,
        resetCapture);
    REQUIRE(resetAuthorized.HasValue());
    Ant::IO::AuthorizedAtomicPath resetToken =
        std::move(resetAuthorized.GetValue());
    CHECK(::DeleteFileW(resetPath.c_str()) == 0);
    CHECK(::GetLastError() == ERROR_SHARING_VIOLATION);
    resetToken.Reset();
    CHECK_FALSE(resetToken.IsValid());
    resetToken.Reset();
    REQUIRE(::DeleteFileW(resetPath.c_str()) != 0);
}

TEST_CASE("Atomic projection derives the record role from the inspected handle after a rename", "[Core][IO][AtomicFileWriter][Authorization][Projection]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "RenamedRecord.scene";
    WriteWholeFile(target, "baseline");

    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult interrupted =
        Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(interrupted.m_Result.IsCommitted());

    const std::filesystem::path embeddedRecordPath =
        interrupted.m_Result.m_Evidence.m_RecordPath;
    const std::string stableRecordBytes = ReadWholeFile(embeddedRecordPath);
    const std::filesystem::path renamedRecordPath =
        directory.GetPath() / "ActuallyInspected.record";
    REQUIRE(::MoveFileExW(
                embeddedRecordPath.c_str(),
                renamedRecordPath.c_str(),
                0) != 0);

    AuthorizationCapture recordCapture;
    Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
        renamedRecordPath,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        recordCapture);
    REQUIRE(authorized.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspected =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    REQUIRE(inspected.HasValue());
    CHECK(inspected.GetValue().GetEvidence().m_RecordPath == embeddedRecordPath);

    Ant::IO::AtomicRecordManifestProjectionResult projected =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE(projected.HasValue());
    const auto roles = projected.GetValue().GetRoles();
    REQUIRE(roles.size() == Ant::IO::AtomicRecordMaxRoles);
    REQUIRE(roles[0].m_Role == Ant::IO::AtomicPathRole::Record);
    const std::u8string actualPathNative =
        recordCapture.m_View.m_CanonicalPath.u8string();
    const std::string actualPathUtf8(
        reinterpret_cast<const char*>(actualPathNative.data()),
        actualPathNative.size());
    const std::u8string embeddedPathNative = embeddedRecordPath.u8string();
    const std::string embeddedPathUtf8(
        reinterpret_cast<const char*>(embeddedPathNative.data()),
        embeddedPathNative.size());
    CHECK(roles[0].m_PathUtf8 == actualPathUtf8);
    CHECK(roles[0].m_PathUtf8 != embeddedPathUtf8);
    CHECK(projected.GetValue().GetStablePrefixBytes().size() ==
          stableRecordBytes.size());
    CHECK(std::equal(
        projected.GetValue().GetStablePrefixBytes().begin(),
        projected.GetValue().GetStablePrefixBytes().end(),
        reinterpret_cast<const std::uint8_t*>(stableRecordBytes.data())));
}

TEST_CASE("Atomic detached projection preserves raw UTF-8 path slices at parser boundaries", "[Core][IO][AtomicFileWriter][Authorization][Projection]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "ProjectionBoundary.scene";
    WriteWholeFile(target, "baseline");

    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFilePrepareResult preparedResult =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(preparedResult.HasValue());
    Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());
    std::string record = ReadWholeFile(prepared.GetEvidence().m_RecordPath);

    std::string targetUtf8(Ant::IO::AtomicRecordMaxPathUtf8Bytes - 4u, 't');
    targetUtf8 += "\xf0\x9f\x98\x80";
    std::string candidateUtf8(Ant::IO::AtomicRecordMaxPathUtf8Bytes - 3u, 'c');
    candidateUtf8 += "\xe2\x82\xac";
    std::string backupUtf8(Ant::IO::AtomicRecordMaxPathUtf8Bytes - 2u, 'b');
    backupUtf8 += "\xc3\xa9";
    REQUIRE(targetUtf8.size() == Ant::IO::AtomicRecordMaxPathUtf8Bytes);
    REQUIRE(candidateUtf8.size() == Ant::IO::AtomicRecordMaxPathUtf8Bytes);
    REQUIRE(backupUtf8.size() == Ant::IO::AtomicRecordMaxPathUtf8Bytes);

    record = ReplaceAtomicRecordRolePath(
        record,
        Ant::IO::AtomicPathRole::Target,
        targetUtf8);
    record = ReplaceAtomicRecordRolePath(
        record,
        Ant::IO::AtomicPathRole::Candidate,
        candidateUtf8);
    record = ReplaceAtomicRecordSnapshotPath(
        record,
        AtomicRecordBaselineSnapshotOffset(record),
        targetUtf8);
    record = ReplaceAtomicRecordSnapshotPath(
        record,
        AtomicRecordCandidateSnapshotOffset(record),
        candidateUtf8);
    record = ReplaceAtomicRecordRolePath(
        record,
        Ant::IO::AtomicPathRole::Backup,
        backupUtf8);
    const std::string frame = MakeAtomicOutcomeFrame();
    for (std::uint32_t index = 0;
         index < Ant::IO::AtomicRecordMaxCompleteFrames;
         ++index)
    {
        record += frame;
    }
    REQUIRE(record.size() <= Ant::IO::AtomicRecordMaxBytes);

    const std::filesystem::path recordPath =
        directory.GetPath() / "ProjectionBoundary.record";
    WriteWholeFile(recordPath, record);
    AuthorizationCapture capture;
    Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
        recordPath,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        capture);
    REQUIRE(authorized.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspected =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    const std::string inspectionReason = inspected.HasValue()
        ? std::string{}
        : inspected.GetError().m_Reason;
    INFO(inspectionReason);
    REQUIRE(inspected.HasValue());
    Ant::IO::AtomicRecordManifestProjectionResult projected =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE(projected.HasValue());
    const Ant::IO::AtomicRecordManifestProjection& projection = projected.GetValue();
    REQUIRE(projection.GetRoles().size() == Ant::IO::AtomicRecordMaxRoles);
    CHECK(projection.GetCompleteFrameCount() ==
          Ant::IO::AtomicRecordMaxCompleteFrames);
    CHECK(projection.GetStablePrefixBytes().size() == record.size());
    CHECK(projection.GetRoles()[1].m_PathUtf8 == targetUtf8);
    CHECK(projection.GetRoles()[2].m_PathUtf8 == candidateUtf8);
    CHECK(projection.GetRoles()[3].m_PathUtf8 == backupUtf8);
    CHECK(projection.GetRoles()[1].m_PathUtf8.ends_with("\xf0\x9f\x98\x80"));
    CHECK(projection.GetRoles()[2].m_PathUtf8.ends_with("\xe2\x82\xac"));
    CHECK(projection.GetRoles()[3].m_PathUtf8.ends_with("\xc3\xa9"));
}

TEST_CASE("Atomic detached projection accepts exact source bounds and preserves its handle-derived record path", "[Core][IO][AtomicFileWriter][Authorization][Projection]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "ProjectionExactBounds.scene";
    WriteWholeFile(target, "baseline");
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFilePrepareResult preparedResult =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(preparedResult.HasValue());
    Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());
    const std::filesystem::path recordPath =
        directory.GetPath() / "ProjectionExactBounds.record";
    WriteWholeFile(recordPath, ReadWholeFile(prepared.GetEvidence().m_RecordPath));

    AuthorizationCapture capture;
    Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
        recordPath,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        capture,
        Ant::IO::AtomicFileTestFault::ProjectionExactBounds);
    REQUIRE(authorized.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspected =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    REQUIRE(inspected.HasValue());
    Ant::IO::AtomicRecordManifestProjectionResult projected =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE(projected.HasValue());
    const Ant::IO::AtomicRecordManifestProjection& projection = projected.GetValue();
    CHECK(projection.GetStablePrefixBytes().size() ==
          Ant::IO::AtomicRecordMaxProjectionStableBytes);
    CHECK(projection.GetCompleteFrameCount() ==
          Ant::IO::AtomicRecordMaxCompleteFrames);
    REQUIRE(projection.GetRoles().size() == Ant::IO::AtomicRecordMaxRoles);
    const std::u8string inspectedPathNative =
        capture.m_View.m_CanonicalPath.u8string();
    const std::string inspectedPathUtf8(
        reinterpret_cast<const char*>(inspectedPathNative.data()),
        inspectedPathNative.size());
    CHECK(projection.GetRoles()[0].m_PathUtf8 == inspectedPathUtf8);
    std::size_t totalPathBytes = projection.GetRoles()[0].m_PathUtf8.size();
    for (std::size_t index = 1; index < projection.GetRoles().size(); ++index)
    {
        CHECK(projection.GetRoles()[index].m_PathUtf8.size() ==
              Ant::IO::AtomicRecordMaxPathUtf8Bytes);
        totalPathBytes += projection.GetRoles()[index].m_PathUtf8.size();
    }
    CHECK(totalPathBytes ==
          inspectedPathUtf8.size() + 3u * Ant::IO::AtomicRecordMaxPathUtf8Bytes);
    const std::span<const std::uint8_t> stable = projection.GetStablePrefixBytes();
    const std::string_view stableView(
        reinterpret_cast<const char*>(stable.data()),
        stable.size());
    CHECK(projection.GetCompletePrefixEvidence() ==
          Ant::IO::AtomicFileWriter::ComputeFingerprint(stableView));

    const Ant::IO::AtomicRecordManifestProjection copied = projection;
    CHECK(copied.GetStablePrefixBytes().size() == stable.size());
    CHECK(std::equal(
        copied.GetStablePrefixBytes().begin(),
        copied.GetStablePrefixBytes().end(),
        stable.begin()));
    REQUIRE(copied.GetRoles().size() == projection.GetRoles().size());
    for (std::size_t index = 0; index < copied.GetRoles().size(); ++index)
    {
        CHECK(copied.GetRoles()[index].m_PathUtf8 ==
              projection.GetRoles()[index].m_PathUtf8);
    }
    CHECK(inspected.GetValue().IsValid());
    CHECK(::DeleteFileW(recordPath.c_str()) == 0);
    CHECK(::GetLastError() == ERROR_SHARING_VIOLATION);
}

TEST_CASE("Atomic detached projection accepts the exact 256 KiB aggregate path-copy bound", "[Core][IO][AtomicFileWriter][Authorization][Projection][RecordLimits]")
{
    ScopedAtomicFileDirectory directory;
    Ant::IO::AtomicRecordInspectionResult inspected =
        InspectProjectionRecordWithFault(
            directory,
            "ProjectionExactAggregate",
            Ant::IO::AtomicFileTestFault::ProjectionExactAggregateBounds);
    REQUIRE(inspected.HasValue());
    const Ant::Guid operationId = inspected.GetValue().GetOperationId();
    const Ant::IO::FileIdentity recordIdentity =
        inspected.GetValue().GetRecordSnapshot().m_File;
    Ant::IO::AtomicRecordManifestProjectionResult projected =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE(projected.HasValue());
    REQUIRE(projected.GetValue().GetRoles().size() ==
            Ant::IO::AtomicRecordMaxRoles);
    std::size_t totalPathBytes = 0;
    for (const Ant::IO::AtomicRecordRoleProjection& role :
         projected.GetValue().GetRoles())
    {
        CHECK(role.m_PathUtf8.size() == Ant::IO::AtomicRecordMaxPathUtf8Bytes);
        totalPathBytes += role.m_PathUtf8.size();
    }
    CHECK(totalPathBytes == Ant::IO::AtomicRecordMaxProjectionPathBytes);
    CHECK(inspected.GetValue().IsValid());
    CHECK(inspected.GetValue().GetOperationId() == operationId);
    CHECK(inspected.GetValue().GetRecordSnapshot().m_File == recordIdentity);

    Ant::IO::AtomicRecordManifestProjectionResult retried =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE(retried.HasValue());
    REQUIRE(retried.GetValue().GetRoles().size() ==
            Ant::IO::AtomicRecordMaxRoles);
    const std::u8string inspectedPathNative =
        inspected.GetValue().GetRecordSnapshot().m_CanonicalPath.u8string();
    const std::string inspectedPathUtf8(
        reinterpret_cast<const char*>(inspectedPathNative.data()),
        inspectedPathNative.size());
    CHECK(retried.GetValue().GetRoles()[0].m_PathUtf8 ==
          inspectedPathUtf8);
}

TEST_CASE("Atomic detached projection rejects aggregate path-copy overflow with a strong retryable failure", "[Core][IO][AtomicFileWriter][Authorization][Projection][RecordLimits]")
{
    ScopedAtomicFileDirectory directory;
    Ant::IO::AtomicRecordInspectionResult inspected =
        InspectProjectionRecordWithFault(
            directory,
            "ProjectionAggregateOverflow",
            Ant::IO::AtomicFileTestFault::ProjectionAggregateLimitsExceeded);
    REQUIRE(inspected.HasValue());
    const Ant::Guid operationId = inspected.GetValue().GetOperationId();
    const Ant::IO::FileIdentity recordIdentity =
        inspected.GetValue().GetRecordSnapshot().m_File;
    Ant::IO::AtomicRecordManifestProjectionResult failed =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
    CHECK(failed.GetError().m_Error ==
          Ant::IO::AtomicFileError::RecordLimitsExceeded);
    CHECK(failed.GetError().m_Phase == Ant::IO::AtomicFilePhase::Reconcile);
    CHECK(inspected.GetValue().IsValid());
    CHECK(inspected.GetValue().GetOperationId() == operationId);
    CHECK(inspected.GetValue().GetRecordSnapshot().m_File == recordIdentity);
    REQUIRE(inspected.GetValue().CopyDetachedProjection().HasValue());
}

TEST_CASE("Atomic detached projection failures are strong and ordinary copies expose bad allocation", "[Core][IO][AtomicFileWriter][Authorization][Projection]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "ProjectionFault.scene";
    WriteWholeFile(target, "baseline");
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "candidate";
    request.m_Operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    Ant::IO::AtomicFilePrepareResult preparedResult =
        Ant::IO::AtomicFileWriter::Prepare(request);
    REQUIRE(preparedResult.HasValue());
    Ant::IO::PreparedAtomicFile prepared = std::move(preparedResult.GetValue());
    const std::filesystem::path recordPath =
        directory.GetPath() / "ProjectionFault.record";
    WriteWholeFile(recordPath, ReadWholeFile(prepared.GetEvidence().m_RecordPath));

    auto inspect = [&](Ant::IO::AtomicFileTestFault fault) {
        AuthorizationCapture capture;
        Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
            recordPath,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
            capture,
            fault);
        REQUIRE(authorized.HasValue());
        return Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    };

    SECTION("logical limit failure leaves the same retained manifest retryable")
    {
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspect(Ant::IO::AtomicFileTestFault::ProjectionLimitsExceeded);
        REQUIRE(inspected.HasValue());
        const Ant::Guid operationId = inspected.GetValue().GetOperationId();
        const Ant::IO::FileIdentity recordIdentity =
            inspected.GetValue().GetRecordSnapshot().m_File;
        Ant::IO::AtomicRecordManifestProjectionResult failed =
            inspected.GetValue().CopyDetachedProjection();
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(failed.GetError().m_Error ==
              Ant::IO::AtomicFileError::RecordLimitsExceeded);
        CHECK(failed.GetError().m_Phase == Ant::IO::AtomicFilePhase::Reconcile);
        CHECK(inspected.GetValue().IsValid());
        CHECK(inspected.GetValue().GetOperationId() == operationId);
        CHECK(inspected.GetValue().GetRecordSnapshot().m_File == recordIdentity);
        CHECK(::DeleteFileW(recordPath.c_str()) == 0);
        CHECK(::GetLastError() == ERROR_SHARING_VIOLATION);
        REQUIRE(inspected.GetValue().CopyDetachedProjection().HasValue());
    }

    SECTION("materialization failure maps bad allocation and permits retry")
    {
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspect(Ant::IO::AtomicFileTestFault::ProjectionResourceExhausted);
        REQUIRE(inspected.HasValue());
        Ant::IO::AtomicRecordManifestProjectionResult failed =
            inspected.GetValue().CopyDetachedProjection();
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError().m_Outcome == Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(failed.GetError().m_Error ==
              Ant::IO::AtomicFileError::ResourceExhausted);
        CHECK(failed.GetError().m_Phase == Ant::IO::AtomicFilePhase::Reconcile);
        CHECK(inspected.GetValue().IsValid());
        REQUIRE(inspected.GetValue().CopyDetachedProjection().HasValue());
    }

    SECTION("failure-result allocation exhaustion is translated without escaping")
    {
        Ant::IO::AtomicRecordInspectionResult inspected =
            inspect(Ant::IO::AtomicFileTestFault::
                        ProjectionFailureResultResourceExhausted);
        REQUIRE(inspected.HasValue());
        std::optional<Ant::IO::AtomicRecordManifestProjectionResult> failed;
        bool bAllocationEscaped = false;
        try
        {
            failed.emplace(inspected.GetValue().CopyDetachedProjection());
        }
        catch (const std::bad_alloc&)
        {
            bAllocationEscaped = true;
        }
        CHECK_FALSE(bAllocationEscaped);
        REQUIRE(failed.has_value());
        REQUIRE_FALSE(failed->HasValue());
        CHECK(failed->GetError().m_Outcome ==
              Ant::IO::AtomicFileOutcome::NotCommitted);
        CHECK(failed->GetError().m_Error ==
              Ant::IO::AtomicFileError::ResourceExhausted);
        CHECK(failed->GetError().m_Phase == Ant::IO::AtomicFilePhase::Reconcile);
        CHECK(inspected.GetValue().IsValid());
        REQUIRE(inspected.GetValue().CopyDetachedProjection().HasValue());
    }

    SECTION("copy construction and assignment throw without changing either value")
    {
        Ant::IO::AtomicRecordInspectionResult normal =
            inspect(Ant::IO::AtomicFileTestFault::None);
        REQUIRE(normal.HasValue());
        Ant::IO::AtomicRecordManifestProjectionResult normalProjection =
            normal.GetValue().CopyDetachedProjection();
        REQUIRE(normalProjection.HasValue());
        Ant::IO::AtomicRecordManifestProjection destination =
            normalProjection.GetValue();
        const std::vector<std::uint8_t> destinationBefore(
            destination.GetStablePrefixBytes().begin(),
            destination.GetStablePrefixBytes().end());
        const Ant::Guid destinationOperation = destination.GetOperationId();

        normal.GetValue().Reset();
        std::string differentRecord = ReadWholeFile(recordPath);
        REQUIRE(differentRecord.size() > 16u);
        differentRecord[16] = static_cast<char>(
            static_cast<std::uint8_t>(differentRecord[16]) ^ 0x5au);
        RechecksumAtomicRecordHeader(differentRecord);
        WriteWholeFile(recordPath, differentRecord);
        Ant::IO::AtomicRecordInspectionResult failing =
            inspect(Ant::IO::AtomicFileTestFault::ProjectionCopyBadAlloc);
        REQUIRE(failing.HasValue());
        Ant::IO::AtomicRecordManifestProjectionResult failingProjection =
            failing.GetValue().CopyDetachedProjection();
        REQUIRE(failingProjection.HasValue());
        Ant::IO::AtomicRecordManifestProjection& source = failingProjection.GetValue();
        const std::vector<std::uint8_t> sourceBefore(
            source.GetStablePrefixBytes().begin(),
            source.GetStablePrefixBytes().end());
        const Ant::Guid sourceOperation = source.GetOperationId();
        REQUIRE(sourceOperation != destinationOperation);
        REQUIRE_FALSE(std::equal(
            source.GetStablePrefixBytes().begin(),
            source.GetStablePrefixBytes().end(),
            destination.GetStablePrefixBytes().begin(),
            destination.GetStablePrefixBytes().end()));

        CHECK_THROWS_AS(
            Ant::IO::AtomicRecordManifestProjection(source),
            std::bad_alloc);
        CHECK_THROWS_AS(destination = source, std::bad_alloc);
        CHECK(source.IsValid());
        CHECK(source.GetOperationId() == sourceOperation);
        CHECK(std::equal(
            source.GetStablePrefixBytes().begin(),
            source.GetStablePrefixBytes().end(),
            sourceBefore.begin(),
            sourceBefore.end()));
        CHECK(destination.IsValid());
        CHECK(destination.GetOperationId() == destinationOperation);
        CHECK(std::equal(
            destination.GetStablePrefixBytes().begin(),
            destination.GetStablePrefixBytes().end(),
            destinationBefore.begin(),
            destinationBefore.end()));
    }
}

TEST_CASE("Atomic install projection marks absent baseline and backup evidence explicitly", "[Core][IO][AtomicFileWriter][Authorization][Projection]")
{
    ScopedAtomicFileDirectory directory;
    const std::filesystem::path target = directory.GetPath() / "ProjectedInstall.scene";
    Ant::IO::AtomicFileTestHooks hooks;
    hooks.m_Fault = Ant::IO::AtomicFileTestFault::Cleanup;
    Ant::IO::AtomicFileRequest request;
    request.m_TargetPath = target;
    request.m_RecordDirectory = directory.GetPath();
    request.m_Content = "installed";
    request.m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
    request.m_Validator = [](std::string_view) { return Ant::Status::Success(); };
    request.m_TestHooks = &hooks;
    Ant::IO::AtomicFileCommitResult committed = Ant::IO::AtomicFileWriter::Write(request);
    REQUIRE(committed.m_Result.IsCommitted());
    REQUIRE(std::filesystem::exists(committed.m_Result.m_Evidence.m_RecordPath));

    AuthorizationCapture capture;
    Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeTestPath(
        committed.m_Result.m_Evidence.m_RecordPath,
        Ant::IO::AtomicPathRole::Record,
        Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
        Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile,
        capture);
    REQUIRE(authorized.HasValue());
    Ant::IO::AtomicRecordInspectionResult inspected =
        Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
            std::move(authorized.GetValue()));
    const std::string installInspectionReason = inspected.HasValue()
        ? std::string{}
        : inspected.GetError().m_Reason;
    INFO(installInspectionReason);
    REQUIRE(inspected.HasValue());
    Ant::IO::AtomicRecordManifestProjectionResult projected =
        inspected.GetValue().CopyDetachedProjection();
    REQUIRE(projected.HasValue());
    REQUIRE(projected.GetValue().GetRoles().size() == 4);
    const auto roles = projected.GetValue().GetRoles();
    CHECK(roles[1].m_Role == Ant::IO::AtomicPathRole::Target);
    CHECK(roles[1].m_ExpectedState == Ant::IO::AtomicPathExpectedState::AbsentLeaf);
    CHECK_FALSE(roles[1].m_bHasClaimedSnapshot);
    CHECK_FALSE(roles[1].m_ClaimedVolume.IsValid());
    CHECK_FALSE(roles[1].m_ClaimedFile.IsValid());
    CHECK_FALSE(roles[1].m_ClaimedContent.IsValid());
    CHECK(roles[3].m_Role == Ant::IO::AtomicPathRole::Backup);
    CHECK(roles[3].m_ExpectedState == Ant::IO::AtomicPathExpectedState::AbsentLeaf);
    CHECK_FALSE(roles[3].m_bHasClaimedSnapshot);
    CHECK_FALSE(roles[3].m_ClaimedVolume.IsValid());
    CHECK_FALSE(roles[3].m_ClaimedFile.IsValid());
    CHECK_FALSE(roles[3].m_ClaimedContent.IsValid());
}
#endif
