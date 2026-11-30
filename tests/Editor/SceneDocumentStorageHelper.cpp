#include "IO/AtomicFileWriter.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Process-test protocol (all modes emit exactly one final `RESULT {json}` line):
//   hold-handle <path> <share-write> <share-delete> <ready> <release> [timeout-ms]
//   attempt-write <path> [UTF-8-content]
//   attempt-rename <source> <destination> [replace|no-replace]
//   attempt-replace-file <replacement> <target> [backup]
//   attempt-delete <path>
//   attempt-remove-directory <path>
//   atomic-write <replace|install> <target> <record-dir> <UTF-8-content>
//                [checkpoint-phase ready release [timeout-ms]]
//   recover-record <record-path>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace
{
    constexpr DWORD DefaultMarkerTimeoutMilliseconds = 120'000;

    class NativeHandle final
    {
    public:
        NativeHandle() noexcept = default;

        explicit NativeHandle(HANDLE handle) noexcept
            : m_Handle(handle)
        {
        }

        NativeHandle(const NativeHandle&) = delete;
        NativeHandle& operator=(const NativeHandle&) = delete;

        NativeHandle(NativeHandle&& other) noexcept
            : m_Handle(std::exchange(other.m_Handle, INVALID_HANDLE_VALUE))
        {
        }

        NativeHandle& operator=(NativeHandle&& other) noexcept
        {
            if (this != &other)
            {
                Reset();
                m_Handle = std::exchange(other.m_Handle, INVALID_HANDLE_VALUE);
            }
            return *this;
        }

        ~NativeHandle()
        {
            Reset();
        }

        [[nodiscard]] bool IsValid() const noexcept
        {
            return m_Handle != INVALID_HANDLE_VALUE;
        }

        [[nodiscard]] HANDLE Get() const noexcept
        {
            return m_Handle;
        }

        [[nodiscard]] DWORD Close() noexcept
        {
            if (!IsValid())
            {
                return ERROR_SUCCESS;
            }

            const HANDLE handle = std::exchange(m_Handle, INVALID_HANDLE_VALUE);
            return ::CloseHandle(handle) != FALSE ? ERROR_SUCCESS : ::GetLastError();
        }

    private:
        void Reset() noexcept
        {
            if (IsValid())
            {
                const HANDLE handle = std::exchange(m_Handle, INVALID_HANDLE_VALUE);
                (void)::CloseHandle(handle);
            }
        }

        HANDLE m_Handle = INVALID_HANDLE_VALUE;
    };

    struct NativeEvidence final
    {
        std::string m_Backend = "unknown";
        std::string m_Volume;
        std::string m_Existence = "Unknown";
        std::string m_File;
        std::string m_Hash;
        std::uint64_t m_ByteCount = 0;
        bool m_bStable = false;
    };

    struct HelperResult final
    {
        std::string m_Mode = "unknown";
        bool m_bSuccess = false;
        std::string m_Backend = "unknown";
        std::string m_Volume;
        std::string m_Existence = "Unknown";
        std::uint32_t m_NativeResult = ERROR_SUCCESS;
        std::string m_Outcome = "NotApplicable";
        std::string m_Error = "NotApplicable";
        std::string m_Phase = "None";
        std::string m_File;
        std::string m_Hash;
        std::uint64_t m_ByteCount = 0;
        bool m_bEvidenceStable = false;
        std::uint64_t m_ProjectionBytes = 0;
        std::uint32_t m_ProjectionRoles = 0;
        bool m_bScanHandlesReleased = false;
        std::string m_Reason;
    };

    [[nodiscard]] std::string JsonEscape(std::string_view input)
    {
        constexpr char HexDigits[] = "0123456789abcdef";
        std::string output;
        output.reserve(input.size() + 8);
        for (const unsigned char character : input)
        {
            switch (character)
            {
            case '\"':
                output += "\\\"";
                break;
            case '\\':
                output += "\\\\";
                break;
            case '\b':
                output += "\\b";
                break;
            case '\f':
                output += "\\f";
                break;
            case '\n':
                output += "\\n";
                break;
            case '\r':
                output += "\\r";
                break;
            case '\t':
                output += "\\t";
                break;
            default:
                if (character < 0x20u)
                {
                    output += "\\u00";
                    output.push_back(HexDigits[character >> 4u]);
                    output.push_back(HexDigits[character & 0x0fu]);
                }
                else
                {
                    output.push_back(static_cast<char>(character));
                }
                break;
            }
        }
        return output;
    }

    int PrintResult(const HelperResult& result)
    {
        std::cout
            << "RESULT {\"mode\":\"" << JsonEscape(result.m_Mode)
            << "\",\"success\":" << (result.m_bSuccess ? "true" : "false")
            << ",\"backend\":\"" << JsonEscape(result.m_Backend)
            << "\",\"volume\":\"" << JsonEscape(result.m_Volume)
            << "\",\"existence\":\"" << JsonEscape(result.m_Existence)
            << "\",\"native\":" << result.m_NativeResult
            << ",\"outcome\":\"" << JsonEscape(result.m_Outcome)
            << "\",\"error\":\"" << JsonEscape(result.m_Error)
            << "\",\"phase\":\"" << JsonEscape(result.m_Phase)
            << "\",\"file\":\"" << JsonEscape(result.m_File)
            << "\",\"hash\":\"" << JsonEscape(result.m_Hash)
            << "\",\"bytes\":" << result.m_ByteCount
            << ",\"evidence_stable\":"
            << (result.m_bEvidenceStable ? "true" : "false")
            << ",\"projection_bytes\":" << result.m_ProjectionBytes
            << ",\"projection_roles\":" << result.m_ProjectionRoles
            << ",\"scan_handles_released\":"
            << (result.m_bScanHandlesReleased ? "true" : "false")
            << ",\"reason\":\"" << JsonEscape(result.m_Reason)
            << "\"}\n";
        std::cout.flush();
        return result.m_bSuccess ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    [[nodiscard]] std::string WideToUtf8(std::wstring_view input)
    {
        if (input.empty())
        {
            return {};
        }

        if (input.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
        {
            throw std::runtime_error("argument is too long to convert to UTF-8");
        }

        const int inputLength = static_cast<int>(input.size());
        const int required = ::WideCharToMultiByte(
            CP_UTF8,
            WC_ERR_INVALID_CHARS,
            input.data(),
            inputLength,
            nullptr,
            0,
            nullptr,
            nullptr);
        if (required <= 0)
        {
            throw std::runtime_error("argument is not valid Unicode");
        }

        std::string output(static_cast<std::size_t>(required), '\0');
        if (::WideCharToMultiByte(
                CP_UTF8,
                WC_ERR_INVALID_CHARS,
                input.data(),
                inputLength,
                output.data(),
                required,
                nullptr,
                nullptr) != required)
        {
            throw std::runtime_error("could not convert argument to UTF-8");
        }
        return output;
    }

    [[nodiscard]] std::wstring NormalizeToken(std::wstring_view token)
    {
        std::wstring normalized;
        normalized.reserve(token.size());
        for (wchar_t character : token)
        {
            if (character == L'-' || character == L'_')
            {
                continue;
            }
            if (character >= L'A' && character <= L'Z')
            {
                character = static_cast<wchar_t>(character - L'A' + L'a');
            }
            normalized.push_back(character);
        }
        return normalized;
    }

    [[nodiscard]] std::wstring Utf8ToWide(std::string_view input)
    {
        if (input.empty())
        {
            return {};
        }
        if (input.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
        {
            throw std::runtime_error("UTF-8 path is too long");
        }
        const int required = ::MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            input.data(),
            static_cast<int>(input.size()),
            nullptr,
            0);
        if (required <= 0)
        {
            throw std::runtime_error("manifest path is not strict UTF-8");
        }
        std::wstring output(static_cast<std::size_t>(required), L'\0');
        if (::MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                input.data(),
                static_cast<int>(input.size()),
                output.data(),
                required) != required)
        {
            throw std::runtime_error("could not convert manifest path from UTF-8");
        }
        return output;
    }

    [[nodiscard]] std::optional<bool> ParseBoolean(std::wstring_view value)
    {
        const std::wstring normalized = NormalizeToken(value);
        if (normalized == L"1" || normalized == L"true" || normalized == L"yes"
            || normalized == L"share")
        {
            return true;
        }
        if (normalized == L"0" || normalized == L"false" || normalized == L"no"
            || normalized == L"deny")
        {
            return false;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DWORD> ParseTimeout(std::wstring_view value)
    {
        if (value.empty())
        {
            return std::nullopt;
        }

        std::wstring owned(value);
        wchar_t* end = nullptr;
        errno = 0;
        const unsigned long long parsed = std::wcstoull(owned.c_str(), &end, 10);
        if (errno != 0 || end == owned.c_str() || *end != L'\0'
            || parsed == 0 || parsed > (std::numeric_limits<DWORD>::max)())
        {
            return std::nullopt;
        }
        return static_cast<DWORD>(parsed);
    }

    [[nodiscard]] Ant::IO::VolumeIdentity MakeVolumeIdentity(
        std::uint64_t serial) noexcept
    {
        Ant::IO::VolumeIdentity identity;
        for (std::size_t byte = 0; byte < sizeof(serial); ++byte)
        {
            identity.m_Value[byte] =
                static_cast<std::uint8_t>(serial >> (byte * 8u));
        }
        return identity;
    }

    [[nodiscard]] std::optional<Ant::IO::FileIdentity> QueryFileIdentity(
        HANDLE handle) noexcept
    {
        FILE_ID_INFO nativeIdentity{};
        if (::GetFileInformationByHandleEx(
                handle,
                FileIdInfo,
                &nativeIdentity,
                sizeof(nativeIdentity)) == FALSE)
        {
            return std::nullopt;
        }

        Ant::IO::FileIdentity identity;
        identity.m_Volume = MakeVolumeIdentity(nativeIdentity.VolumeSerialNumber);
        static_assert(
            sizeof(nativeIdentity.FileId.Identifier) == identity.m_Value.size());
        for (std::size_t byte = 0; byte < identity.m_Value.size(); ++byte)
        {
            identity.m_Value[byte] = nativeIdentity.FileId.Identifier[byte];
        }
        return identity;
    }

    [[nodiscard]] std::optional<std::uint64_t> QueryFileSize(HANDLE handle) noexcept
    {
        LARGE_INTEGER size{};
        if (::GetFileSizeEx(handle, &size) == FALSE || size.QuadPart < 0)
        {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(size.QuadPart);
    }

    [[nodiscard]] bool ReadExactPass(
        HANDLE handle,
        std::uint64_t expectedByteCount,
        std::string& output) noexcept
    {
        if (expectedByteCount
            > static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)()))
        {
            return false;
        }

        try
        {
            output.resize(static_cast<std::size_t>(expectedByteCount));
            LARGE_INTEGER zero{};
            if (::SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN) == FALSE)
            {
                output.clear();
                return false;
            }

            std::size_t completed = 0;
            while (completed < output.size())
            {
                const std::size_t remaining = output.size() - completed;
                const DWORD requested = static_cast<DWORD>(
                    (std::min)(remaining, static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())));
                DWORD read = 0;
                if (::ReadFile(
                        handle,
                        output.data() + completed,
                        requested,
                        &read,
                        nullptr) == FALSE
                    || read == 0)
                {
                    output.clear();
                    return false;
                }
                completed += read;
            }

            char trailingByte = '\0';
            DWORD trailingRead = 0;
            if (::ReadFile(
                    handle,
                    &trailingByte,
                    1,
                    &trailingRead,
                    nullptr) == FALSE
                || trailingRead != 0)
            {
                output.clear();
                return false;
            }
            return true;
        }
        catch (...)
        {
            output.clear();
            return false;
        }
    }

    struct StableHandleSnapshot final
    {
        Ant::IO::FileIdentity m_Identity;
        std::uint64_t m_ByteCount = 0;
        std::string m_Bytes;
        bool m_bStable = false;
    };

    [[nodiscard]] StableHandleSnapshot CaptureStableHandleSnapshot(
        HANDLE handle) noexcept
    {
        StableHandleSnapshot snapshot;
        LARGE_INTEGER originalPosition{};
        LARGE_INTEGER zero{};
        if (::SetFilePointerEx(handle, zero, &originalPosition, FILE_CURRENT) == FALSE)
        {
            return snapshot;
        }

        const std::optional<Ant::IO::FileIdentity> initialIdentity =
            QueryFileIdentity(handle);
        const std::optional<std::uint64_t> initialSize = QueryFileSize(handle);
        if (initialIdentity.has_value())
        {
            snapshot.m_Identity = *initialIdentity;
        }
        if (initialSize.has_value())
        {
            snapshot.m_ByteCount = *initialSize;
        }

        std::string firstBytes;
        std::string secondBytes;
        bool stable = initialIdentity.has_value() && initialSize.has_value()
            && ReadExactPass(handle, *initialSize, firstBytes);

        const std::optional<Ant::IO::FileIdentity> middleIdentity =
            QueryFileIdentity(handle);
        const std::optional<std::uint64_t> middleSize = QueryFileSize(handle);
        stable = stable && middleIdentity.has_value() && middleSize.has_value()
            && *middleIdentity == *initialIdentity && *middleSize == *initialSize
            && ReadExactPass(handle, *initialSize, secondBytes);

        const std::optional<Ant::IO::FileIdentity> finalIdentity =
            QueryFileIdentity(handle);
        const std::optional<std::uint64_t> finalSize = QueryFileSize(handle);
        stable = stable && finalIdentity.has_value() && finalSize.has_value()
            && *finalIdentity == *initialIdentity && *finalSize == *initialSize
            && firstBytes == secondBytes;

        if (::SetFilePointerEx(handle, originalPosition, nullptr, FILE_BEGIN) == FALSE)
        {
            stable = false;
        }

        if (stable)
        {
            snapshot.m_Bytes = std::move(firstBytes);
            snapshot.m_bStable = true;
        }
        return snapshot;
    }

    [[nodiscard]] NativeEvidence ProbeHandle(HANDLE handle) noexcept
    {
        NativeEvidence evidence;
        evidence.m_Existence = "Present";

        wchar_t fileSystemName[64]{};
        if (::GetVolumeInformationByHandleW(
                handle,
                nullptr,
                0,
                nullptr,
                nullptr,
                nullptr,
                fileSystemName,
                static_cast<DWORD>(std::size(fileSystemName))) != FALSE)
        {
            try
            {
                evidence.m_Backend = WideToUtf8(fileSystemName);
            }
            catch (...)
            {
                evidence.m_Backend = "unknown";
            }
        }

        StableHandleSnapshot snapshot = CaptureStableHandleSnapshot(handle);
        if (snapshot.m_Identity.IsValid())
        {
            try
            {
                evidence.m_Volume = snapshot.m_Identity.m_Volume.ToHexString();
                evidence.m_File = snapshot.m_Identity.ToHexString();
            }
            catch (...)
            {
                evidence.m_Volume.clear();
                evidence.m_File.clear();
            }
        }
        evidence.m_ByteCount = snapshot.m_ByteCount;
        evidence.m_bStable = snapshot.m_bStable;

        if (snapshot.m_bStable)
        {
            try
            {
                evidence.m_Hash =
                    Ant::IO::AtomicFileWriter::ComputeFingerprint(
                        snapshot.m_Bytes).ToHexString();
            }
            catch (...)
            {
                evidence.m_Hash.clear();
            }
        }
        return evidence;
    }

    [[nodiscard]] NativeEvidence ProbePath(const std::filesystem::path& path) noexcept
    {
        NativeHandle handle(::CreateFileW(
            path.c_str(),
            GENERIC_READ,
            // A successful evidence probe proves that no write-access handle
            // was already open and prevents a new writer for both exact read
            // passes. Delete sharing stays enabled so validation-share tests
            // do not accidentally characterize a stronger namespace lock.
            FILE_SHARE_READ | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr));
        if (handle.IsValid())
        {
            return ProbeHandle(handle.Get());
        }

        NativeEvidence evidence;
        const DWORD attributes = ::GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES)
        {
            evidence.m_Existence = "Present";
        }
        else
        {
            const DWORD nativeError = ::GetLastError();
            if (nativeError == ERROR_FILE_NOT_FOUND || nativeError == ERROR_PATH_NOT_FOUND)
            {
                evidence.m_Existence = "Absent";
            }
        }
        return evidence;
    }

    void CopyEvidence(HelperResult& result, const NativeEvidence& evidence)
    {
        result.m_Backend = evidence.m_Backend;
        result.m_Volume = evidence.m_Volume;
        result.m_Existence = evidence.m_Existence;
        result.m_File = evidence.m_File;
        result.m_Hash = evidence.m_Hash;
        result.m_ByteCount = evidence.m_ByteCount;
        result.m_bEvidenceStable = evidence.m_bStable;
    }

    [[nodiscard]] DWORD WriteMarker(const wchar_t* markerPath) noexcept
    {
        NativeHandle marker(::CreateFileW(
            markerPath,
            GENERIC_WRITE,
            FILE_SHARE_READ,
            nullptr,
            CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
            nullptr));
        if (!marker.IsValid())
        {
            return ::GetLastError();
        }

        constexpr char MarkerContents[] = "ready\n";
        DWORD written = 0;
        if (::WriteFile(
                marker.Get(),
                MarkerContents,
                static_cast<DWORD>(sizeof(MarkerContents) - 1),
                &written,
                nullptr) == FALSE)
        {
            return ::GetLastError();
        }
        if (written != sizeof(MarkerContents) - 1)
        {
            return ERROR_WRITE_FAULT;
        }
        if (::FlushFileBuffers(marker.Get()) == FALSE)
        {
            return ::GetLastError();
        }
        return marker.Close();
    }

    [[nodiscard]] DWORD WaitForReleaseMarker(
        const wchar_t* releaseMarker,
        DWORD timeoutMilliseconds) noexcept
    {
        const ULONGLONG started = ::GetTickCount64();
        for (;;)
        {
            if (::GetFileAttributesW(releaseMarker) != INVALID_FILE_ATTRIBUTES)
            {
                return ERROR_SUCCESS;
            }

            const DWORD nativeError = ::GetLastError();
            if (nativeError != ERROR_FILE_NOT_FOUND && nativeError != ERROR_PATH_NOT_FOUND)
            {
                return nativeError;
            }
            if (::GetTickCount64() - started >= timeoutMilliseconds)
            {
                return ERROR_TIMEOUT;
            }
            ::Sleep(10);
        }
    }

    [[nodiscard]] const char* AtomicOutcomeName(
        Ant::IO::AtomicFileOutcome outcome) noexcept
    {
        switch (outcome)
        {
        case Ant::IO::AtomicFileOutcome::NotCommitted:
            return "NotCommitted";
        case Ant::IO::AtomicFileOutcome::Committed:
            return "Committed";
        case Ant::IO::AtomicFileOutcome::Indeterminate:
            return "Indeterminate";
        }
        return "Unknown";
    }

    [[nodiscard]] const char* AtomicPhaseName(Ant::IO::AtomicFilePhase phase) noexcept
    {
        switch (phase)
        {
        case Ant::IO::AtomicFilePhase::ProbeBackend:
            return "ProbeBackend";
        case Ant::IO::AtomicFilePhase::OpenBaseline:
            return "OpenBaseline";
        case Ant::IO::AtomicFilePhase::CreateCandidate:
            return "CreateCandidate";
        case Ant::IO::AtomicFilePhase::WriteCandidate:
            return "WriteCandidate";
        case Ant::IO::AtomicFilePhase::FlushCandidate:
            return "FlushCandidate";
        case Ant::IO::AtomicFilePhase::CloseCandidate:
            return "CloseCandidate";
        case Ant::IO::AtomicFilePhase::ReadBackCandidate:
            return "ReadBackCandidate";
        case Ant::IO::AtomicFilePhase::ValidateCandidate:
            return "ValidateCandidate";
        case Ant::IO::AtomicFilePhase::PersistPreReplaceRecord:
            return "PersistPreReplaceRecord";
        case Ant::IO::AtomicFilePhase::FinalRevalidate:
            return "FinalRevalidate";
        case Ant::IO::AtomicFilePhase::NamespaceReplace:
            return "NamespaceReplace";
        case Ant::IO::AtomicFilePhase::Reconcile:
            return "Reconcile";
        case Ant::IO::AtomicFilePhase::PersistObservedOutcome:
            return "PersistObservedOutcome";
        case Ant::IO::AtomicFilePhase::Cleanup:
            return "Cleanup";
        }
        return "Unknown";
    }

    [[nodiscard]] const char* AtomicErrorName(Ant::IO::AtomicFileError error) noexcept
    {
        switch (error)
        {
        case Ant::IO::AtomicFileError::None:
            return "None";
        case Ant::IO::AtomicFileError::IoFailure:
            return "IoFailure";
        case Ant::IO::AtomicFileError::ValidationFailed:
            return "ValidationFailed";
        case Ant::IO::AtomicFileError::Conflict:
            return "Conflict";
        case Ant::IO::AtomicFileError::UnsupportedAtomicReplace:
            return "UnsupportedAtomicReplace";
        case Ant::IO::AtomicFileError::CorruptRecoveryRecord:
            return "CorruptRecoveryRecord";
        case Ant::IO::AtomicFileError::RecordLimitsExceeded:
            return "RecordLimitsExceeded";
        case Ant::IO::AtomicFileError::ResourceExhausted:
            return "ResourceExhausted";
        }
        return "Unknown";
    }

    [[nodiscard]] std::optional<Ant::IO::AtomicFilePhase> ParseAtomicPhase(
        std::wstring_view value)
    {
        const std::wstring normalized = NormalizeToken(value);
        using Phase = Ant::IO::AtomicFilePhase;
        if (normalized == L"probebackend") return Phase::ProbeBackend;
        if (normalized == L"openbaseline") return Phase::OpenBaseline;
        if (normalized == L"createcandidate") return Phase::CreateCandidate;
        if (normalized == L"writecandidate") return Phase::WriteCandidate;
        if (normalized == L"flushcandidate") return Phase::FlushCandidate;
        if (normalized == L"closecandidate") return Phase::CloseCandidate;
        if (normalized == L"readbackcandidate") return Phase::ReadBackCandidate;
        if (normalized == L"validatecandidate") return Phase::ValidateCandidate;
        if (normalized == L"persistprereplacerecord") return Phase::PersistPreReplaceRecord;
        if (normalized == L"finalrevalidate") return Phase::FinalRevalidate;
        if (normalized == L"namespacereplace") return Phase::NamespaceReplace;
        if (normalized == L"reconcile") return Phase::Reconcile;
        if (normalized == L"persistobservedoutcome") return Phase::PersistObservedOutcome;
        if (normalized == L"cleanup") return Phase::Cleanup;
        return std::nullopt;
    }

    struct CheckpointState final
    {
        Ant::IO::AtomicFilePhase m_Phase = Ant::IO::AtomicFilePhase::ProbeBackend;
        std::uint32_t m_DesiredOccurrence = 1;
        std::atomic<std::uint32_t> m_ObservedOccurrences = 0;
        std::wstring m_ReadyMarker;
        std::wstring m_ReleaseMarker;
        DWORD m_TimeoutMilliseconds = DefaultMarkerTimeoutMilliseconds;
        std::atomic<bool> m_bTriggered = false;
        std::atomic<DWORD> m_NativeResult = ERROR_SUCCESS;
    };

    void PauseAtCheckpoint(void* context, Ant::IO::AtomicFilePhase phase) noexcept
    {
        CheckpointState& state = *static_cast<CheckpointState*>(context);
        if (phase != state.m_Phase)
        {
            return;
        }
        const std::uint32_t occurrence =
            state.m_ObservedOccurrences.fetch_add(1) + 1;
        if (occurrence != state.m_DesiredOccurrence ||
            state.m_bTriggered.exchange(true))
        {
            return;
        }

        DWORD nativeResult = WriteMarker(state.m_ReadyMarker.c_str());
        if (nativeResult == ERROR_SUCCESS)
        {
            nativeResult = WaitForReleaseMarker(
                state.m_ReleaseMarker.c_str(),
                state.m_TimeoutMilliseconds);
        }
        state.m_NativeResult.store(nativeResult);
    }

    HelperResult InvalidArguments(std::string mode, std::string reason)
    {
        return HelperResult{
            .m_Mode = std::move(mode),
            .m_bSuccess = false,
            .m_Backend = "unknown",
            .m_Volume = {},
            .m_NativeResult = ERROR_INVALID_PARAMETER,
            .m_Outcome = "NotApplicable",
            .m_Error = "NotApplicable",
            .m_Phase = "ParseArguments",
            .m_File = {},
            .m_Hash = {},
            .m_Reason = std::move(reason),
        };
    }

    HelperResult RunHoldHandle(int argc, wchar_t** argv)
    {
        if (argc != 7 && argc != 8)
        {
            return InvalidArguments(
                "hold-handle",
                "expected: hold-handle <path> <share-write> <share-delete> "
                "<ready-marker> <release-marker> [timeout-ms]");
        }

        const std::optional<bool> shareWrite = ParseBoolean(argv[3]);
        const std::optional<bool> shareDelete = ParseBoolean(argv[4]);
        const std::optional<DWORD> timeout = argc == 8
            ? ParseTimeout(argv[7])
            : std::optional<DWORD>(DefaultMarkerTimeoutMilliseconds);
        if (!shareWrite.has_value() || !shareDelete.has_value() || !timeout.has_value())
        {
            return InvalidArguments(
                "hold-handle",
                "share flags must be 0/1 and timeout must be a positive DWORD");
        }

        DWORD shareMode = FILE_SHARE_READ;
        if (*shareWrite)
        {
            shareMode |= FILE_SHARE_WRITE;
        }
        if (*shareDelete)
        {
            shareMode |= FILE_SHARE_DELETE;
        }

        const std::filesystem::path target(argv[2]);
        NativeHandle handle(::CreateFileW(
            target.c_str(),
            GENERIC_READ,
            shareMode,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr));

        HelperResult result;
        result.m_Mode = "hold-handle";
        result.m_Phase = "OpenReadHandle";
        if (!handle.IsValid())
        {
            result.m_NativeResult = ::GetLastError();
            result.m_Reason = "could not open held handle";
            return result;
        }
        // Characterize the retained handle with the caller-selected sharing,
        // but gather report evidence through a separate short-lived handle
        // that denies write sharing. This makes a successful hash proof
        // independent of whether the retained handle later allows writers.
        CopyEvidence(result, ProbePath(target));

        result.m_Phase = "SignalReady";
        result.m_NativeResult = WriteMarker(argv[5]);
        if (result.m_NativeResult != ERROR_SUCCESS)
        {
            result.m_Reason = "could not create and flush readiness marker";
            return result;
        }

        result.m_Phase = "WaitForRelease";
        result.m_NativeResult = WaitForReleaseMarker(argv[6], *timeout);
        if (result.m_NativeResult != ERROR_SUCCESS)
        {
            result.m_Reason = "release marker did not arrive";
            return result;
        }

        result.m_Phase = "Released";
        result.m_bSuccess = true;
        return result;
    }

    [[nodiscard]] DWORD WriteAll(HANDLE handle, std::string_view bytes) noexcept
    {
        LARGE_INTEGER zero{};
        if (::SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN) == FALSE)
        {
            return ::GetLastError();
        }

        std::size_t completed = 0;
        while (completed < bytes.size())
        {
            const std::size_t remaining = bytes.size() - completed;
            const DWORD requested = static_cast<DWORD>(
                (std::min)(remaining, static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())));
            DWORD written = 0;
            if (::WriteFile(
                    handle,
                    bytes.data() + completed,
                    requested,
                    &written,
                    nullptr) == FALSE)
            {
                return ::GetLastError();
            }
            if (written == 0)
            {
                return ERROR_WRITE_FAULT;
            }
            completed += written;
        }
        return ERROR_SUCCESS;
    }

    HelperResult RunAttemptWrite(int argc, wchar_t** argv)
    {
        if (argc != 3 && argc != 4)
        {
            return InvalidArguments(
                "attempt-write",
                "expected: attempt-write <path> [UTF-8-content]");
        }

        const std::filesystem::path target(argv[2]);
        const std::string content = argc == 4
            ? WideToUtf8(argv[3])
            : std::string("helper-write");
        const NativeEvidence before = ProbePath(target);

        HelperResult result;
        result.m_Mode = "attempt-write";
        result.m_Phase = "OpenGenericWrite";
        CopyEvidence(result, before);

        NativeHandle handle(::CreateFileW(
            target.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr));
        if (!handle.IsValid())
        {
            result.m_NativeResult = ::GetLastError();
            result.m_Reason = "GENERIC_WRITE open failed";
            return result;
        }

        result.m_Phase = "Write";
        result.m_NativeResult = WriteAll(handle.Get(), content);
        if (result.m_NativeResult == ERROR_SUCCESS
            && ::FlushFileBuffers(handle.Get()) == FALSE)
        {
            result.m_NativeResult = ::GetLastError();
            result.m_Phase = "Flush";
        }
        const DWORD closeResult = handle.Close();
        if (result.m_NativeResult == ERROR_SUCCESS && closeResult != ERROR_SUCCESS)
        {
            result.m_NativeResult = closeResult;
            result.m_Phase = "Close";
        }
        if (result.m_NativeResult != ERROR_SUCCESS)
        {
            result.m_Reason = "in-place write failed";
            return result;
        }

        CopyEvidence(result, ProbePath(target));
        result.m_Phase = "Complete";
        result.m_bSuccess = true;
        return result;
    }

    HelperResult RunAttemptRename(int argc, wchar_t** argv)
    {
        if (argc != 4 && argc != 5)
        {
            return InvalidArguments(
                "attempt-rename",
                "expected: attempt-rename <source> <destination> [replace|no-replace]");
        }

        bool replaceExisting = false;
        if (argc == 5)
        {
            const std::wstring option = NormalizeToken(argv[4]);
            if (option == L"replace" || option == L"1")
            {
                replaceExisting = true;
            }
            else if (option != L"noreplace" && option != L"0")
            {
                return InvalidArguments(
                    "attempt-rename",
                    "rename option must be replace or no-replace");
            }
        }

        const std::filesystem::path source(argv[2]);
        const std::filesystem::path destination(argv[3]);
        const NativeEvidence before = ProbePath(source);
        const DWORD flags = replaceExisting ? MOVEFILE_REPLACE_EXISTING : 0;
        const BOOL moved = ::MoveFileExW(source.c_str(), destination.c_str(), flags);
        const DWORD nativeResult = moved != FALSE ? ERROR_SUCCESS : ::GetLastError();

        HelperResult result;
        result.m_Mode = "attempt-rename";
        result.m_Phase = replaceExisting ? "ReplacePathname" : "RenamePathname";
        result.m_NativeResult = nativeResult;
        if (moved != FALSE)
        {
            CopyEvidence(result, ProbePath(destination));
        }
        else if (replaceExisting)
        {
            // A failed replace reports the protected destination, not the
            // disposable source contender. Probe after the namespace call so
            // the RESULT line never substitutes stale pre-call evidence.
            CopyEvidence(result, ProbePath(destination));
        }
        else
        {
            CopyEvidence(result, before);
        }
        result.m_bSuccess = moved != FALSE;
        if (!result.m_bSuccess)
        {
            result.m_Reason = "MoveFileExW failed";
        }
        return result;
    }

    HelperResult RunAttemptReplaceFile(int argc, wchar_t** argv)
    {
        if (argc != 4 && argc != 5)
        {
            return InvalidArguments(
                "attempt-replace-file",
                "expected: attempt-replace-file <replacement> <target> [backup]");
        }
        const std::filesystem::path replacement(argv[2]);
        const std::filesystem::path target(argv[3]);
        const wchar_t* backup = argc == 5 ? argv[4] : nullptr;
        const BOOL replaced = ::ReplaceFileW(
            target.c_str(),
            replacement.c_str(),
            backup,
            REPLACEFILE_IGNORE_MERGE_ERRORS,
            nullptr,
            nullptr);
        HelperResult result;
        result.m_Mode = "attempt-replace-file";
        result.m_Phase = "ReplaceFileW";
        result.m_NativeResult = replaced != FALSE ? ERROR_SUCCESS : ::GetLastError();
        CopyEvidence(result, ProbePath(target));
        result.m_bSuccess = replaced != FALSE;
        if (!result.m_bSuccess)
        {
            result.m_Reason = "ReplaceFileW failed";
        }
        return result;
    }

    HelperResult RunAttemptDelete(int argc, wchar_t** argv)
    {
        if (argc != 3)
        {
            return InvalidArguments(
                "attempt-delete",
                "expected: attempt-delete <path>");
        }

        const std::filesystem::path target(argv[2]);
        const NativeEvidence before = ProbePath(target);
        const BOOL deleted = ::DeleteFileW(target.c_str());
        const DWORD nativeResult = deleted != FALSE ? ERROR_SUCCESS : ::GetLastError();

        HelperResult result;
        result.m_Mode = "attempt-delete";
        result.m_Phase = "DeletePathname";
        result.m_NativeResult = nativeResult;
        CopyEvidence(result, before);
        result.m_bSuccess = deleted != FALSE;
        if (!result.m_bSuccess)
        {
            result.m_Reason = "DeleteFileW failed";
        }
        return result;
    }

    HelperResult RunAttemptRemoveDirectory(int argc, wchar_t** argv)
    {
        if (argc != 3)
        {
            return InvalidArguments(
                "attempt-remove-directory",
                "expected: attempt-remove-directory <path>");
        }

        const std::filesystem::path target(argv[2]);
        const NativeEvidence before = ProbePath(target);
        const BOOL removed = ::RemoveDirectoryW(target.c_str());
        const DWORD nativeResult = removed != FALSE ? ERROR_SUCCESS : ::GetLastError();

        HelperResult result;
        result.m_Mode = "attempt-remove-directory";
        result.m_Phase = "RemoveDirectoryPathname";
        result.m_NativeResult = nativeResult;
        CopyEvidence(result, before);
        result.m_bSuccess = removed != FALSE;
        if (!result.m_bSuccess)
        {
            result.m_Reason = "RemoveDirectoryW failed";
        }
        return result;
    }

    bool AcceptAuthorizedPath(
        void*,
        const Ant::IO::AtomicPathAuthorizationView&) noexcept
    {
        return true;
    }

    [[nodiscard]] std::optional<Ant::IO::AtomicPathExpectedState>
    ObserveExpectedState(const std::filesystem::path& path) noexcept
    {
        const DWORD attributes = ::GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES)
        {
            return Ant::IO::AtomicPathExpectedState::ExistingRegularFile;
        }
        const DWORD nativeError = ::GetLastError();
        if (nativeError == ERROR_FILE_NOT_FOUND || nativeError == ERROR_PATH_NOT_FOUND)
        {
            return Ant::IO::AtomicPathExpectedState::AbsentLeaf;
        }
        return std::nullopt;
    }

    [[nodiscard]] Ant::IO::AtomicPathAuthorizationResult AuthorizeRecoveryPath(
        const std::filesystem::path& path,
        Ant::IO::AtomicPathRole role,
        Ant::IO::AtomicPathExpectedState expectedState,
        Ant::IO::AtomicPathPurpose purpose)
    {
        Ant::IO::AtomicPathAuthorizationRequest request;
        request.m_Path = path;
        request.m_Role = role;
        request.m_ExpectedState = expectedState;
        request.m_Purpose = purpose;
        request.m_Authorize = &AcceptAuthorizedPath;
        return Ant::IO::AtomicFileWriter::AuthorizePath(request);
    }

    void CopyAtomicResult(HelperResult& result, const Ant::IO::AtomicFileResult& atomicResult)
    {
        result.m_NativeResult = atomicResult.m_NativeError;
        result.m_Outcome = AtomicOutcomeName(atomicResult.m_Outcome);
        result.m_Error = AtomicErrorName(atomicResult.m_Error);
        result.m_Phase = AtomicPhaseName(atomicResult.m_Phase);
        result.m_Reason = atomicResult.m_Reason;
        result.m_Backend = atomicResult.m_Evidence.m_BackendName.empty()
            ? "unknown"
            : atomicResult.m_Evidence.m_BackendName;
        const Ant::IO::FileSnapshotEvidence* snapshot = nullptr;
        if (atomicResult.m_Evidence.m_ObservedTarget.m_bPresent)
        {
            snapshot = &atomicResult.m_Evidence.m_ObservedTarget;
        }
        else if (atomicResult.m_Evidence.m_Candidate.m_bPresent)
        {
            snapshot = &atomicResult.m_Evidence.m_Candidate;
        }
        else if (atomicResult.m_Evidence.m_Baseline.m_bPresent)
        {
            snapshot = &atomicResult.m_Evidence.m_Baseline;
        }
        if (snapshot != nullptr)
        {
            result.m_Volume = snapshot->m_Volume.ToHexString();
            result.m_Existence = "Present";
            result.m_File = snapshot->m_File.ToHexString();
            result.m_Hash = snapshot->m_Content.ToHexString();
            result.m_ByteCount = snapshot->m_Content.m_ByteCount;
            result.m_bEvidenceStable = snapshot->m_File.IsValid()
                && snapshot->m_Content.IsValid();
        }
    }

    HelperResult RunRecoverRecord(int argc, wchar_t** argv)
    {
        if (argc != 3)
        {
            return InvalidArguments(
                "recover-record",
                "expected: recover-record <record-path>");
        }

        HelperResult result;
        result.m_Mode = "recover-record";
        result.m_Phase = "AuthorizeInitialRecord";
        const std::filesystem::path recordPath(argv[2]);
        Ant::IO::AtomicPathAuthorizationResult initialRecord = AuthorizeRecoveryPath(
            recordPath,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile);
        if (!initialRecord.HasValue())
        {
            CopyAtomicResult(result, initialRecord.GetError());
            return result;
        }

        result.m_Phase = "InspectInitialRecord";
        Ant::IO::AtomicRecordInspectionResult initialInspection =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(initialRecord.GetValue()));
        if (!initialInspection.HasValue())
        {
            CopyAtomicResult(result, initialInspection.GetError());
            return result;
        }
        Ant::IO::InspectedAtomicRecordManifest initialManifest =
            std::move(initialInspection.GetValue());

        result.m_Phase = "CopyDetachedProjection";
        Ant::IO::AtomicRecordManifestProjectionResult projectionResult =
            initialManifest.CopyDetachedProjection();
        if (!projectionResult.HasValue())
        {
            CopyAtomicResult(result, projectionResult.GetError());
            return result;
        }
        Ant::IO::AtomicRecordManifestProjection projection =
            std::move(projectionResult.GetValue());
        result.m_ProjectionBytes = projection.GetStablePrefixBytes().size();
        result.m_ProjectionRoles =
            static_cast<std::uint32_t>(projection.GetRoles().size());

        result.m_Phase = "ReleaseInitialScan";
        std::vector<Ant::IO::AuthorizedAtomicPath> scanParticipants;
        scanParticipants.reserve(3);
        for (const Ant::IO::AtomicRecordRoleProjection& role : projection.GetRoles())
        {
            if (role.m_Role == Ant::IO::AtomicPathRole::Record)
            {
                continue;
            }
            const std::filesystem::path path(Utf8ToWide(role.m_PathUtf8));
            const std::optional<Ant::IO::AtomicPathExpectedState> expected =
                ObserveExpectedState(path);
            if (!expected.has_value())
            {
                result.m_NativeResult = ::GetLastError();
                result.m_Reason = "could not observe a projected participant state";
                return result;
            }
            Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeRecoveryPath(
                path,
                role.m_Role,
                *expected,
                Ant::IO::AtomicPathPurpose::ReconcileParticipant);
            if (!authorized.HasValue())
            {
                CopyAtomicResult(result, authorized.GetError());
                return result;
            }
            scanParticipants.emplace_back(std::move(authorized.GetValue()));
        }

        for (Ant::IO::AuthorizedAtomicPath& participant : scanParticipants)
        {
            participant.Reset();
        }
        scanParticipants.clear();
        initialManifest.Reset();
        result.m_bScanHandlesReleased = !initialManifest.IsValid();
        if (!projection.IsValid() || projection.GetRoles().size() != result.m_ProjectionRoles ||
            projection.GetStablePrefixBytes().size() != result.m_ProjectionBytes)
        {
            result.m_Reason = "detached projection changed after releasing scan handles";
            return result;
        }

        result.m_Phase = "AuthorizeFreshRecord";
        Ant::IO::AtomicPathAuthorizationResult freshRecord = AuthorizeRecoveryPath(
            recordPath,
            Ant::IO::AtomicPathRole::Record,
            Ant::IO::AtomicPathExpectedState::ExistingRegularFile,
            Ant::IO::AtomicPathPurpose::RecordInspectionAndReconcile);
        if (!freshRecord.HasValue())
        {
            CopyAtomicResult(result, freshRecord.GetError());
            return result;
        }
        Ant::IO::AtomicRecordInspectionResult freshInspection =
            Ant::IO::AtomicFileWriter::InspectRecordManifestReadOnly(
                std::move(freshRecord.GetValue()));
        if (!freshInspection.HasValue())
        {
            CopyAtomicResult(result, freshInspection.GetError());
            return result;
        }
        Ant::IO::InspectedAtomicRecordManifest freshManifest =
            std::move(freshInspection.GetValue());
        Ant::IO::AtomicRecordManifestProjectionResult freshProjection =
            freshManifest.CopyDetachedProjection();
        if (!freshProjection.HasValue() ||
            !std::ranges::equal(
                projection.GetStablePrefixBytes(),
                freshProjection.GetValue().GetStablePrefixBytes()))
        {
            result.m_Reason = "fresh record scan changed the validated stable prefix";
            return result;
        }

        const Ant::IO::AtomicFileEvidence& evidence = freshManifest.GetEvidence();
        const std::array<std::pair<Ant::IO::AtomicPathRole, const std::filesystem::path*>, 3>
            rolePaths = {{
                {Ant::IO::AtomicPathRole::Target, &evidence.m_TargetPath},
                {Ant::IO::AtomicPathRole::Candidate, &evidence.m_CandidatePath},
                {Ant::IO::AtomicPathRole::Backup, &evidence.m_BackupPath},
            }};
        std::vector<Ant::IO::AuthorizedAtomicPath> roles;
        roles.reserve(rolePaths.size());
        result.m_Phase = "AuthorizeFreshParticipants";
        for (const auto& [role, path] : rolePaths)
        {
            const std::optional<Ant::IO::AtomicPathExpectedState> expected =
                ObserveExpectedState(*path);
            if (!expected.has_value())
            {
                result.m_NativeResult = ::GetLastError();
                result.m_Reason = "could not observe a fresh participant state";
                return result;
            }
            Ant::IO::AtomicPathAuthorizationResult authorized = AuthorizeRecoveryPath(
                *path,
                role,
                *expected,
                Ant::IO::AtomicPathPurpose::ReconcileParticipant);
            if (!authorized.HasValue())
            {
                CopyAtomicResult(result, authorized.GetError());
                return result;
            }
            roles.emplace_back(std::move(authorized.GetValue()));
        }

        result.m_Phase = "BindAuthorizedReconcile";
        Ant::IO::AtomicReconcileAuthorizationResult bound =
            Ant::IO::AtomicFileWriter::BindAuthorizedReconcile(
                std::move(freshManifest),
                std::move(roles));
        if (!bound.HasValue())
        {
            CopyAtomicResult(result, bound.GetError());
            return result;
        }
        result.m_Phase = "ReconcileAuthorized";
        const Ant::IO::AtomicFileResult reconciled =
            Ant::IO::AtomicFileWriter::ReconcileAuthorized(
                std::move(bound.GetValue()));
        CopyAtomicResult(result, reconciled);
        result.m_bSuccess = reconciled.m_Outcome != Ant::IO::AtomicFileOutcome::Indeterminate;
        return result;
    }

    HelperResult RunAtomicWrite(int argc, wchar_t** argv)
    {
        if (argc != 6 && argc != 9 && argc != 10)
        {
            return InvalidArguments(
                "atomic-write",
                "expected: atomic-write <replace|install> <target> <record-directory> "
                "<UTF-8-content> [checkpoint-phase ready-marker release-marker [timeout-ms]]");
        }

        Ant::IO::AtomicFileOperation operation;
        const std::wstring operationName = NormalizeToken(argv[2]);
        if (operationName == L"replace" || operationName == L"replaceexisting")
        {
            operation = Ant::IO::AtomicFileOperation::ReplaceExisting;
        }
        else if (operationName == L"install" || operationName == L"installifabsent")
        {
            operation = Ant::IO::AtomicFileOperation::InstallIfAbsent;
        }
        else
        {
            return InvalidArguments(
                "atomic-write",
                "operation must be replace or install");
        }

        CheckpointState checkpoint;
        Ant::IO::AtomicFileTestHooks hooks;
        const Ant::IO::AtomicFileTestHooks* hooksPointer = nullptr;
        if (argc >= 9)
        {
            const std::wstring checkpointToken = NormalizeToken(argv[6]);
            const bool bSecondCleanup = checkpointToken == L"cleanup2";
            const std::optional<Ant::IO::AtomicFilePhase> checkpointPhase =
                bSecondCleanup
                ? std::optional<Ant::IO::AtomicFilePhase>(
                      Ant::IO::AtomicFilePhase::Cleanup)
                : ParseAtomicPhase(argv[6]);
            const std::optional<DWORD> timeout = argc == 10
                ? ParseTimeout(argv[9])
                : std::optional<DWORD>(DefaultMarkerTimeoutMilliseconds);
            if (!checkpointPhase.has_value() || !timeout.has_value())
            {
                return InvalidArguments(
                    "atomic-write",
                    "checkpoint phase is unknown or timeout is invalid");
            }

            checkpoint.m_Phase = *checkpointPhase;
            checkpoint.m_DesiredOccurrence = bSecondCleanup ? 2u : 1u;
            checkpoint.m_ReadyMarker = argv[7];
            checkpoint.m_ReleaseMarker = argv[8];
            checkpoint.m_TimeoutMilliseconds = *timeout;
            hooks.m_CheckpointContext = &checkpoint;
            hooks.m_Checkpoint = &PauseAtCheckpoint;
            hooksPointer = &hooks;
        }

        const std::string content = WideToUtf8(argv[5]);
        Ant::IO::AtomicFileRequest request{
            .m_TargetPath = std::filesystem::path(argv[3]),
            .m_RecordDirectory = std::filesystem::path(argv[4]),
            .m_Content = content,
            .m_Operation = operation,
            .m_Validator = [](std::string_view) { return Ant::Status::Success(); },
            .m_TestHooks = hooksPointer,
        };

        Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& atomicResult = commit.m_Result;

        HelperResult result;
        result.m_Mode = "atomic-write";
        result.m_NativeResult = atomicResult.m_NativeError;
        result.m_Outcome = AtomicOutcomeName(atomicResult.m_Outcome);
        result.m_Error = AtomicErrorName(atomicResult.m_Error);
        result.m_Phase = AtomicPhaseName(atomicResult.m_Phase);
        result.m_Reason = atomicResult.m_Reason;
        result.m_Backend = atomicResult.m_Evidence.m_BackendName.empty()
            ? "unknown"
            : atomicResult.m_Evidence.m_BackendName;

        const Ant::IO::FileSnapshotEvidence* snapshot = nullptr;
        if (atomicResult.m_Evidence.m_ObservedTarget.m_bPresent)
        {
            snapshot = &atomicResult.m_Evidence.m_ObservedTarget;
        }
        else if (atomicResult.m_Evidence.m_Candidate.m_bPresent)
        {
            snapshot = &atomicResult.m_Evidence.m_Candidate;
        }
        else if (atomicResult.m_Evidence.m_Baseline.m_bPresent)
        {
            snapshot = &atomicResult.m_Evidence.m_Baseline;
        }
        if (snapshot != nullptr)
        {
            result.m_Volume = snapshot->m_Volume.ToHexString();
            result.m_Existence = "Present";
            result.m_File = snapshot->m_File.ToHexString();
            result.m_Hash = snapshot->m_Content.ToHexString();
            result.m_ByteCount = snapshot->m_Content.m_ByteCount;
            result.m_bEvidenceStable = snapshot->m_File.IsValid()
                && snapshot->m_Content.IsValid();
        }

        DWORD checkpointResult = checkpoint.m_NativeResult.load();
        if (hooksPointer != nullptr && !checkpoint.m_bTriggered.load()
            && checkpointResult == ERROR_SUCCESS)
        {
            checkpointResult = ERROR_NOT_FOUND;
            result.m_Reason = "requested checkpoint was not reached";
        }
        if (result.m_NativeResult == ERROR_SUCCESS && checkpointResult != ERROR_SUCCESS)
        {
            result.m_NativeResult = checkpointResult;
            if (checkpoint.m_bTriggered.load())
            {
                result.m_Reason = "checkpoint marker protocol failed";
            }
        }
        result.m_bSuccess = atomicResult.m_Outcome == Ant::IO::AtomicFileOutcome::Committed
            && checkpointResult == ERROR_SUCCESS;
        return result;
    }
}

int wmain(int argc, wchar_t** argv)
{
    std::string mode = "unknown";
    try
    {
        if (argc >= 2)
        {
            mode = WideToUtf8(argv[1]);
        }
        if (argc < 2)
        {
            return PrintResult(InvalidArguments(
                "unknown",
                "expected a helper mode"));
        }

        if (mode == "hold-handle")
        {
            return PrintResult(RunHoldHandle(argc, argv));
        }
        if (mode == "attempt-write")
        {
            return PrintResult(RunAttemptWrite(argc, argv));
        }
        if (mode == "attempt-rename")
        {
            return PrintResult(RunAttemptRename(argc, argv));
        }
        if (mode == "attempt-replace-file")
        {
            return PrintResult(RunAttemptReplaceFile(argc, argv));
        }
        if (mode == "attempt-delete")
        {
            return PrintResult(RunAttemptDelete(argc, argv));
        }
        if (mode == "attempt-remove-directory")
        {
            return PrintResult(RunAttemptRemoveDirectory(argc, argv));
        }
        if (mode == "atomic-write")
        {
            return PrintResult(RunAtomicWrite(argc, argv));
        }
        if (mode == "recover-record")
        {
            return PrintResult(RunRecoverRecord(argc, argv));
        }
        return PrintResult(InvalidArguments(mode, "unknown helper mode"));
    }
    catch (const std::exception& exception)
    {
        HelperResult result;
        result.m_Mode = std::move(mode);
        result.m_NativeResult = ERROR_UNHANDLED_EXCEPTION;
        result.m_Phase = "UnhandledException";
        result.m_Reason = exception.what();
        return PrintResult(result);
    }
    catch (...)
    {
        HelperResult result;
        result.m_Mode = std::move(mode);
        result.m_NativeResult = ERROR_UNHANDLED_EXCEPTION;
        result.m_Phase = "UnhandledException";
        result.m_Reason = "unknown exception";
        return PrintResult(result);
    }
}

#else

namespace
{
    [[nodiscard]] std::string EscapeStubJson(std::string_view input)
    {
        constexpr char HexDigits[] = "0123456789abcdef";
        std::string output;
        output.reserve(input.size() + 8);
        for (const unsigned char character : input)
        {
            switch (character)
            {
            case '\"':
                output += "\\\"";
                break;
            case '\\':
                output += "\\\\";
                break;
            case '\b':
                output += "\\b";
                break;
            case '\f':
                output += "\\f";
                break;
            case '\n':
                output += "\\n";
                break;
            case '\r':
                output += "\\r";
                break;
            case '\t':
                output += "\\t";
                break;
            default:
                if (character < 0x20u)
                {
                    output += "\\u00";
                    output.push_back(HexDigits[character >> 4u]);
                    output.push_back(HexDigits[character & 0x0fu]);
                }
                else
                {
                    output.push_back(static_cast<char>(character));
                }
                break;
            }
        }
        return output;
    }
}

int main(int argc, char** argv)
{
    const std::string_view mode = argc >= 2 ? argv[1] : "unknown";
    std::cout
        << "RESULT {\"mode\":\"" << EscapeStubJson(mode)
        << "\",\"success\":false,\"backend\":\"unsupported\","
           "\"volume\":\"\",\"existence\":\"Unknown\",\"native\":0,"
           "\"outcome\":\"NotCommitted\","
           "\"error\":\"UnsupportedAtomicReplace\","
           "\"phase\":\"UnsupportedPlatform\",\"file\":\"\",\"hash\":\"\","
           "\"bytes\":0,\"evidence_stable\":false,"
           "\"reason\":\"Windows helper modes are unavailable\"}\n";
    return EXIT_FAILURE;
}

#endif
