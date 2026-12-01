#pragma once

#include "IO/NativeIoPath.h"

#include <cstring>
#include <filesystem>
#include <stdexcept>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#undef GetObject
#endif

namespace Ant::Cook
{
#if defined(_WIN32)
    // Keep the private report's file identity alive across publication. Rollback
    // opens the installed name without delete sharing, verifies that identity,
    // then deletes through that same handle.
    class CookReportRollback final
    {
    public:
        CookReportRollback(const std::filesystem::path& candidate, const std::filesystem::path& target)
            : m_Target(Ant::Core::ToNativeIoPath(target))
        {
            m_Original = CreateFileW(Ant::Core::ToNativeIoPath(candidate).c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (m_Original == INVALID_HANDLE_VALUE || !GetIdentity(m_Original, m_Identity))
            {
                CloseOriginal();
                throw std::runtime_error("could not retain the private cook report identity");
            }
        }

        ~CookReportRollback() { CloseOriginal(); }

        CookReportRollback(const CookReportRollback&) = delete;
        CookReportRollback& operator=(const CookReportRollback&) = delete;

        [[nodiscard]] bool RemoveIfUnchanged() const noexcept
        {
            const HANDLE target = CreateFileW(m_Target.c_str(), DELETE | FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (target == INVALID_HANDLE_VALUE)
            {
                const auto error = GetLastError();
                return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
            }

            FILE_ID_INFO observed{};
            FILE_DISPOSITION_INFO disposition{ TRUE };
            const bool removed = GetIdentity(target, observed) &&
                observed.VolumeSerialNumber == m_Identity.VolumeSerialNumber &&
                std::memcmp(observed.FileId.Identifier, m_Identity.FileId.Identifier,
                    sizeof(observed.FileId.Identifier)) == 0 &&
                SetFileInformationByHandle(target, FileDispositionInfo, &disposition, sizeof(disposition)) != 0;
            const bool closed = CloseHandle(target) != 0;
            return removed && closed;
        }

    private:
        static bool GetIdentity(HANDLE file, FILE_ID_INFO& identity) noexcept
        {
            return GetFileInformationByHandleEx(file, FileIdInfo, &identity, sizeof(identity)) != 0;
        }

        void CloseOriginal() noexcept
        {
            if (m_Original != INVALID_HANDLE_VALUE)
            {
                CloseHandle(m_Original);
            }
        }

        std::filesystem::path m_Target;
        FILE_ID_INFO m_Identity{};
        HANDLE m_Original = INVALID_HANDLE_VALUE;
    };
#endif
}
