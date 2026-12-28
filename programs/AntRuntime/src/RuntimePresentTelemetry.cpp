#include "RuntimePresentTelemetry.h"

#include "IO/NativeIoPath.h"

#include <algorithm>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fcntl.h>
#if defined(_WIN32)
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

namespace Ant::Game
{
    namespace
    {
        constexpr std::size_t MaxIntervals = 16384;
        constexpr auto CadencePeriod = std::chrono::seconds(5);
        constexpr auto FlushPeriod = std::chrono::seconds(1);

        std::FILE* CreateCsv(const std::filesystem::path& path)
        {
#if defined(_WIN32)
            int descriptor = -1;
            const int error = _wsopen_s(&descriptor, path.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY |
                _O_NOINHERIT, _SH_DENYWR, _S_IREAD | _S_IWRITE);
            if (error != 0)
                throw std::system_error(error, std::generic_category());
            auto* file = _fdopen(descriptor, "wb");
#else
            const int descriptor = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
            if (descriptor < 0)
                throw std::system_error(errno, std::generic_category());
            auto* file = fdopen(descriptor, "wb");
#endif
            if (!file)
            {
                const int error = errno;
#if defined(_WIN32)
                (void)_close(descriptor);
#else
                (void)close(descriptor);
#endif
                throw std::system_error(error, std::generic_category());
            }
            return file;
        }
    }

    RuntimePresentTelemetry::RuntimePresentTelemetry(bool collectCadence, const std::filesystem::path& csvPath)
        : m_CollectCadence(collectCadence)
    {
        if (m_CollectCadence)
            m_Intervals.reserve(MaxIntervals);
        if (csvPath.empty())
            return;

        const auto utf8 = csvPath.u8string();
        m_CsvName.assign(utf8.begin(), utf8.end());
        try
        {
            const auto native = Ant::Core::ToNativeIoPath(std::filesystem::absolute(csvPath));
            std::filesystem::create_directories(native.parent_path());
            m_Csv.reset(CreateCsv(native));
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("could not create new --frame-times CSV " + m_CsvName + ": " + error.what());
        }
        if (std::fputs("frame,elapsed_us,interval_us\n", m_Csv.get()) == EOF || std::fflush(m_Csv.get()) != 0)
            throw std::runtime_error(WriteFailure().GetError());
    }

    Ant::Status RuntimePresentTelemetry::Present(std::uint64_t frame, Clock::time_point now)
    {
        if (!m_FirstPresent)
        {
            m_FirstPresent = now;
            m_NextFlush = now + FlushPeriod;
        }
        const auto last = std::exchange(m_LastPresent, now);
        if (m_CollectCadence && last && m_Intervals.size() < MaxIntervals)
        {
            m_Intervals.push_back(now - *last);
            m_MeasuredTime += now - *last;
        }
        if (m_Csv)
        {
            const auto micros = [](Clock::duration elapsed) {
                return static_cast<long long>(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
            };
            const auto number = static_cast<unsigned long long>(frame);
            const auto elapsed = micros(now - *m_FirstPresent);
            const int written = last ? std::fprintf(m_Csv.get(), "%llu,%lld,%lld\n", number, elapsed, micros(now - *last)) :
                std::fprintf(m_Csv.get(), "%llu,%lld,\n", number, elapsed);
            if (written < 0)
                return WriteFailure();
            if (now >= m_NextFlush)
            {
                if (std::fflush(m_Csv.get()) != 0)
                    return WriteFailure();
                m_NextFlush = now + FlushPeriod;
            }
        }
        return Ant::Status::Success();
    }

    std::optional<RuntimePresentTelemetry::Cadence> RuntimePresentTelemetry::TakeCadence(bool final)
    {
        const auto count = m_Intervals.size();
        if (count == 0 || (!final && m_MeasuredTime < CadencePeriod && count < MaxIntervals))
            return std::nullopt;

        const auto milliseconds = [](Clock::duration elapsed) {
            return std::chrono::duration<double, std::milli>(elapsed).count();
        };
        const auto over33 = std::ranges::count_if(m_Intervals, [](Clock::duration elapsed) {
            return elapsed > std::chrono::milliseconds(33);
        });
        const auto max = std::ranges::max(m_Intervals);
        const auto percentile = [&](std::size_t percent) {
            const auto index = (count * percent + 99) / 100 - 1;
            const auto nth = m_Intervals.begin() + static_cast<std::ptrdiff_t>(index);
            std::nth_element(m_Intervals.begin(), nth, m_Intervals.end());
            return milliseconds(*nth);
        };
        const double seconds = std::chrono::duration<double>(m_MeasuredTime).count();
        const Cadence result{count, static_cast<std::size_t>(over33), seconds > 0 ? count / seconds : 0.0,
            percentile(50), percentile(95), percentile(99), milliseconds(max)};
        m_Intervals.clear();
        m_MeasuredTime = {};
        return result;
    }

    void RuntimePresentTelemetry::ResetContinuity() noexcept
    {
        m_LastPresent.reset();
        m_Intervals.clear();
        m_MeasuredTime = {};
    }

    Ant::Status RuntimePresentTelemetry::CloseCsv()
    {
        if (m_Csv && std::fclose(m_Csv.release()) != 0)
            return WriteFailure();
        return Ant::Status::Success();
    }

    Ant::Status RuntimePresentTelemetry::WriteFailure() const
    {
        return Ant::Status::Failure("could not write --frame-times CSV " + m_CsvName);
    }
}
