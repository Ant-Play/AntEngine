#pragma once
#include "Math/Vector.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace Ant::Audio
{
    struct AudioPlaybackStats
    {
        bool m_bDevice = false;
        std::uint64_t m_OneShots = 0, m_StreamBytes = 0, m_Loops = 0;
        std::uint32_t m_ActiveVoices = 0;
    };
    [[nodiscard]] std::array<float, 2> SpatialStereoMix(const Ant::Math::Vector3& listener,
                                                        double yawRadians,
                                                        const Ant::Math::Vector3& emitter,
                                                        float audibleRange) noexcept;

    class AudioDevice final
    {
      public:
        AudioDevice();
        ~AudioDevice();
        AudioDevice(const AudioDevice&) = delete;
        AudioDevice& operator=(const AudioDevice&) = delete;
        void RegisterEffect(std::string key, const std::filesystem::path& file,
                            std::string_view digest);
        void SetAmbient(const std::filesystem::path& file, std::string_view digest, float gain);
        void Play(std::string_view key, std::optional<Ant::Math::Vector3> position, float gain,
                  float range);
        void Update(const Ant::Math::Vector3& listener, double yawRadians, bool paused,
                    float volume);
        [[nodiscard]] AudioPlaybackStats GetStats() const noexcept;

      private:
        struct Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
} // namespace Ant::Audio
