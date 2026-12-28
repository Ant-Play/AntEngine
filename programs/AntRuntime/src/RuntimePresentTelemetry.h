#pragma once

#include "Misc/Result.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Ant::Game
{
    class RuntimePresentTelemetry final
    {
    public:
        using Clock = std::chrono::steady_clock;

        struct Cadence final
        {
            std::size_t m_Frames, m_Over33Milliseconds;
            double m_Fps, m_P50Milliseconds, m_P95Milliseconds, m_P99Milliseconds, m_MaxMilliseconds;
        };

        RuntimePresentTelemetry(bool collectCadence, const std::filesystem::path& csvPath);

        [[nodiscard]] Ant::Status Present(std::uint64_t frame, Clock::time_point now);
        [[nodiscard]] std::optional<Cadence> TakeCadence(bool final = false);
        void ResetContinuity() noexcept;
        [[nodiscard]] Ant::Status CloseCsv();

    private:
        [[nodiscard]] Ant::Status WriteFailure() const;

        const bool m_CollectCadence;
        std::string m_CsvName;
        std::unique_ptr<std::FILE, decltype(&std::fclose)> m_Csv{nullptr, &std::fclose};
        std::optional<Clock::time_point> m_FirstPresent, m_LastPresent;
        Clock::time_point m_NextFlush;
        Clock::duration m_MeasuredTime{};
        std::vector<Clock::duration> m_Intervals;
    };
}
