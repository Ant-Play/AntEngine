#pragma once
#include "Math/Vector.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace Ant::Audio
{
    enum class MixBus : std::uint8_t { Ambient, Effects, Interface };
    struct AudioPlaybackStats
    {
        bool m_bDevice = false;
        std::uint64_t m_OneShots = 0, m_StreamBytes = 0, m_Loops = 0;
        std::uint32_t m_ActiveVoices = 0;
        std::uint64_t m_StreamSamples=0, m_Starved=0, m_Glitches=0;
        std::uint64_t m_Restarts=0, m_Stolen=0, m_Declined=0, m_StoppedEmitters=0;
        std::array<double,3> m_Gains{1,1,1};
        // Last mixer quantum, ahead of the user's master volume. Never read system audio.
        std::array<float,2> m_Peak{}, m_Rms{};
        bool m_bMetered=false;
    };
    [[nodiscard]] std::array<float, 2> SpatialStereoMix(const Ant::Math::Vector3& listener,
                                                        double yawRadians,
                                                        const Ant::Math::Vector3& emitter,
                                                        float audibleRange) noexcept;

    class AudioDevice final
    {
      public:
        explicit AudioDevice(bool meter=false);
        ~AudioDevice();
        AudioDevice(const AudioDevice&) = delete;
        AudioDevice& operator=(const AudioDevice&) = delete;
        void RegisterEffect(std::string key, const std::filesystem::path& file,
                            std::string_view digest);
        void SetAmbient(const std::filesystem::path& file, std::string_view digest, float gain);
        void Play(std::string_view key, std::optional<Ant::Math::Vector3> position, float gain,
                  float range, MixBus bus=MixBus::Effects, int priority=50, std::string owner={});
        void SetGains(std::array<double,3> gains);
        void TrackEmitters(const std::function<std::optional<Ant::Math::Vector3>(std::string_view)>& resolve);
        void Reopen();
        void Update(const Ant::Math::Vector3& listener, double yawRadians, bool paused,
                    float volume);
        [[nodiscard]] AudioPlaybackStats GetStats() const noexcept;

      private:
        struct Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
} // namespace Ant::Audio
