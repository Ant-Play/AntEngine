#pragma once

#include "IO/NativeIoPath.h"

#include <filesystem>
#include <stdexcept>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#undef GetObject
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace Ant::GameBuild
{
    class CacheKeyLock final
    {
    public:
        explicit CacheKeyLock(const std::filesystem::path& path)
        {
            const auto native = Ant::Core::ToNativeIoPath(path);
#if defined(_WIN32)
            m_File = CreateFileW(native.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (m_File != INVALID_HANDLE_VALUE)
            {
                OVERLAPPED offset{};
                if (LockFileEx(m_File, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &offset)) return;
                CloseHandle(m_File);
            }
#else
            m_File = open(native.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0666);
            if (m_File >= 0)
            {
                int acquired;
                do { acquired = flock(m_File, LOCK_EX); } while (acquired == -1 && errno == EINTR);
                if (acquired == 0) return;
                close(m_File);
            }
#endif
            throw std::runtime_error("could not lock derived key " + path.filename().string());
        }

        ~CacheKeyLock()
        {
#if defined(_WIN32)
            OVERLAPPED offset{};
            (void)UnlockFileEx(m_File, 0, 1, 0, &offset);
            CloseHandle(m_File);
#else
            close(m_File);
#endif
        }

        CacheKeyLock(const CacheKeyLock&) = delete;
        CacheKeyLock& operator=(const CacheKeyLock&) = delete;

    private:
#if defined(_WIN32)
        HANDLE m_File = INVALID_HANDLE_VALUE;
#else
        int m_File = -1;
#endif
    };
}
