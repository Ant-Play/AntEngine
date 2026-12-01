#include "AudioDevice.h"
#include "Cryptography/Sha256.h"
#include "IO/NativeIoPath.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <wrl/client.h>
#include <xaudio2.h>
#endif

namespace Ant::Audio
{
    using Ant::Math::Vector3;
    std::array<float, 2> SpatialStereoMix(const Vector3& listener, double yaw,
                                          const Vector3& source, float range) noexcept
    {
        const auto delta = source - listener;
        const double distance = delta.Length();
        const double pan =
            distance > 0.00001
                ? std::clamp((-std::sin(yaw) * delta.X() + std::cos(yaw) * delta.Y()) / distance,
                             -1.0, 1.0)
                : 0.0;
        const double distanceGain = std::clamp(1.0 - distance / std::max(0.01f, range), 0.0, 1.0);
        return {static_cast<float>(distanceGain * distanceGain * std::sqrt(0.5 * (1.0 - pan))),
                static_cast<float>(distanceGain * distanceGain * std::sqrt(0.5 * (1.0 + pan)))};
    }

    namespace
    {
        struct Wave
        {
            std::ifstream m_Input;
            std::uint32_t m_SampleRate = 0;
            std::uint16_t m_Channels = 0;
            std::streamoff m_Offset = 0;
            std::uint32_t m_Length = 0;
        };

        std::uint32_t U32(const unsigned char* p)
        {
            return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8u) |
                   (static_cast<std::uint32_t>(p[2]) << 16u) |
                   (static_cast<std::uint32_t>(p[3]) << 24u);
        }

        Wave OpenWave(const std::filesystem::path& file, std::string_view expected)
        {
            Wave wave;
            auto& input = wave.m_Input;
            input.open(Ant::Core::ToNativeIoPath(file), std::ios::binary);
            if (!input)
                throw std::runtime_error("cannot open audio file " + file.string());
            // Hash and subsequently stream the very same handle, even if another file is installed
            // at this path.
            Ant::Sha256Hasher hasher;
            std::array<char, 65536> block;
            std::uint64_t size = 0;
            while (input.read(block.data(), block.size()) || input.gcount())
            {
                const auto count = static_cast<std::size_t>(input.gcount());
                size += count;
                hasher.Update(std::as_bytes(std::span(block.data(), count)));
            }
            if (!input.eof())
                throw std::runtime_error("audio read failed");
            std::string actual;
            constexpr char Hex[] = "0123456789abcdef";
            for (auto b : hasher.Finalize())
            {
                actual += Hex[b >> 4u];
                actual += Hex[b & 15u];
            }
            if (actual != expected)
                throw std::runtime_error("audio payload hash mismatch");
            input.clear();
            input.seekg(0);
            std::array<unsigned char, 16> data{};
            auto get = [&](int n) {
                if (!input.read(reinterpret_cast<char*>(data.data()), n))
                    throw std::runtime_error("incomplete WAV chunk");
            };
            get(12);
            if (std::memcmp(data.data(), "RIFF", 4) || std::memcmp(data.data() + 8, "WAVE", 4))
                throw std::runtime_error("expected RIFF/WAVE audio");
            const auto end = static_cast<std::uint64_t>(U32(data.data() + 4)) + 8;
            if (end > size)
                throw std::runtime_error("truncated RIFF size");
            for (std::uint64_t pos = 12; pos + 8 <= end;)
            {
                input.seekg(static_cast<std::streamoff>(pos));
                get(8);
                const auto length = U32(data.data() + 4);
                const bool format = std::memcmp(data.data(), "fmt ", 4) == 0;
                const bool payload = std::memcmp(data.data(), "data", 4) == 0;
                pos += 8;
                if (length > end - pos)
                    throw std::runtime_error("invalid WAV chunk extent");
                if (format)
                {
                    if (length < 16)
                        throw std::runtime_error("short WAV format");
                    get(16);
                    wave.m_Channels = static_cast<std::uint16_t>(data[2] | (data[3] << 8u));
                    wave.m_SampleRate = U32(data.data() + 4);
                    if (data[0] != 1 || data[1] != 0 || data[14] != 16 || data[15] != 0 ||
                        wave.m_Channels < 1 || wave.m_Channels > 2 || wave.m_SampleRate < 8000 ||
                        wave.m_SampleRate > 96000 ||
                        (data[12] | (data[13] << 8u)) != wave.m_Channels * 2 ||
                        U32(data.data() + 8) != wave.m_SampleRate * wave.m_Channels * 2)
                        throw std::runtime_error("expected mono or stereo PCM16 WAV");
                }
                if (payload)
                {
                    wave.m_Offset = static_cast<std::streamoff>(pos);
                    wave.m_Length = length;
                }
                pos += static_cast<std::uint64_t>(length) + (length & 1u);
            }
            if (!wave.m_Length || !wave.m_Channels || wave.m_Length % (wave.m_Channels * 2))
                throw std::runtime_error("invalid WAV sample frames");
            input.seekg(wave.m_Offset);
            return wave;
        }

#if defined(_WIN32)
        WAVEFORMATEX Format(const Wave& wave)
        {
            WAVEFORMATEX desc{};
            desc.wFormatTag = WAVE_FORMAT_PCM;
            desc.nChannels = wave.m_Channels;
            desc.nSamplesPerSec = wave.m_SampleRate;
            desc.wBitsPerSample = 16;
            desc.nBlockAlign = static_cast<WORD>(wave.m_Channels * 2);
            desc.nAvgBytesPerSec = desc.nSamplesPerSec * desc.nBlockAlign;
            return desc;
        }
        void Check(HRESULT hr, const char* operation)
        {
            if (FAILED(hr))
                throw std::runtime_error(std::string(operation) + " failed (" + std::to_string(hr) +
                                         ")");
        }

        class StreamingVoice final : public IXAudio2VoiceCallback
        {
          public:
            StreamingVoice(IXAudio2& device, Wave&& source, float gain, std::atomic_uint64_t& bytes,
                           std::atomic_uint64_t& loops)
                : m_Source(std::move(source)), m_Bytes(bytes), m_Loops(loops)
            {
                const auto format = Format(m_Source);
                m_Wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                if (!m_Wake)
                    throw std::runtime_error("cannot create audio stream signal");
                try
                {
                    Check(device.CreateSourceVoice(&m_Voice, &format, 0, 1.0f, this),
                          "create ambient voice");
                    Check(m_Voice->SetVolume(gain), "ambient gain");
                    Check(m_Voice->Start(), "start ambient stream");
                    m_Thread = std::thread([this] { Feed(); });
                }
                catch (...)
                {
                    if (m_Voice)
                        m_Voice->DestroyVoice();
                    CloseHandle(m_Wake);
                    throw;
                }
            }
            ~StreamingVoice()
            {
                m_Stop.store(true);
                SetEvent(m_Wake);
                if (m_Thread.joinable())
                    m_Thread.join();
                m_Voice->DestroyVoice();
                CloseHandle(m_Wake);
            }
            void Verify() const
            {
                if (m_Failed.load())
                    throw std::runtime_error("ambient audio stream failed");
            }
            void STDMETHODCALLTYPE OnBufferEnd(void*) override
            {
                SetEvent(m_Wake);
            }
            void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override
            {
                m_Failed.store(true);
                SetEvent(m_Wake);
            }
            void STDMETHODCALLTYPE OnBufferStart(void*) override {}
            void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
            void STDMETHODCALLTYPE OnStreamEnd() override {}
            void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
            void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}

          private:
            void Feed()
            {
                std::size_t slot = 0;
                std::uint32_t remaining = m_Source.m_Length;
                while (!m_Stop.load() && !m_Failed.load())
                {
                    XAUDIO2_VOICE_STATE state{};
                    m_Voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
                    if (state.BuffersQueued >= m_Blocks.size())
                    {
                        WaitForSingleObject(m_Wake, INFINITE);
                        continue;
                    }
                    if (!remaining)
                    {
                        m_Source.m_Input.clear();
                        m_Source.m_Input.seekg(m_Source.m_Offset);
                        remaining = m_Source.m_Length;
                        ++m_Loops;
                    }
                    auto& block = m_Blocks[slot];
                    const auto n = std::min(remaining, static_cast<std::uint32_t>(block.size()));
                    if (!m_Source.m_Input.read(reinterpret_cast<char*>(block.data()), n))
                    {
                        m_Failed.store(true);
                        return;
                    }
                    XAUDIO2_BUFFER buffer{};
                    buffer.pAudioData = block.data();
                    buffer.AudioBytes = n;
                    if (FAILED(m_Voice->SubmitSourceBuffer(&buffer)))
                    {
                        m_Failed.store(true);
                        return;
                    }
                    remaining -= n;
                    m_Bytes.fetch_add(n);
                    slot = (slot + 1) % m_Blocks.size();
                }
            }
            Wave m_Source;
            std::atomic_uint64_t& m_Bytes;
            std::atomic_uint64_t& m_Loops;
            std::array<std::array<BYTE, 8192>, 3> m_Blocks{};
            IXAudio2SourceVoice* m_Voice = nullptr;
            HANDLE m_Wake = nullptr;
            std::atomic_bool m_Stop = false, m_Failed = false;
            std::thread m_Thread;
        };
#endif
    } // namespace

    struct AudioDevice::Impl
    {
        struct Effect
        {
            Wave m_Wave;
            std::vector<unsigned char> m_Bytes;
        };
        std::map<std::string, Effect, std::less<>> m_Effects;
        Vector3 m_Listener{};
        double m_Yaw = 0;
        bool m_Paused = false;
        float m_Volume = 1;
        std::atomic_uint64_t m_Bytes = 0, m_Loops = 0;
        std::uint64_t m_Played = 0;
#if defined(_WIN32)
        struct Voice
        {
            IXAudio2SourceVoice* m_Voice;
            std::optional<Vector3> m_Emitter;
            float m_Range;
        };
        Microsoft::WRL::ComPtr<IXAudio2> m_Device;
        IXAudio2MasteringVoice* m_Master = nullptr;
        Ant::UniquePtr<StreamingVoice> m_Ambient;
        std::vector<Voice> m_Voices;
        bool m_Uninitialize = false;
        Impl()
        {
            m_Uninitialize = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            if (SUCCEEDED(XAudio2Create(&m_Device)) &&
                FAILED(m_Device->CreateMasteringVoice(&m_Master, 2, 48000)))
                m_Device.Reset();
            m_Voices.reserve(16);
        }
        ~Impl()
        {
            m_Ambient.Reset();
            for (auto& v : m_Voices)
                v.m_Voice->DestroyVoice();
            if (m_Master)
                m_Master->DestroyVoice();
            m_Device.Reset();
            if (m_Uninitialize)
                CoUninitialize();
        }
        void Pan(const Voice& voice) const
        {
            if (!voice.m_Emitter)
                return;
            const auto gains = SpatialStereoMix(m_Listener, m_Yaw, *voice.m_Emitter, voice.m_Range);
            Check(voice.m_Voice->SetOutputMatrix(m_Master, 1, 2, gains.data()), "spatial audio");
        }
#endif
    };

    AudioDevice::AudioDevice() : m_Impl(Ant::MakeUnique<Impl>()) {}
    AudioDevice::~AudioDevice() = default;

    void AudioDevice::RegisterEffect(std::string key, const std::filesystem::path& path,
                                     std::string_view digest)
    {
        auto wave = OpenWave(path, digest);
        if (wave.m_Length > 8u * 1024u * 1024u)
            throw std::runtime_error("one-shot exceeds the resident audio budget");
        if (wave.m_Channels != 1)
            throw std::runtime_error("positioned one-shots require a mono source");
        std::vector<unsigned char> samples(wave.m_Length);
        if (!wave.m_Input.read(reinterpret_cast<char*>(samples.data()), wave.m_Length))
            throw std::runtime_error("could not read one-shot samples");
        wave.m_Input.close();
        if (!m_Impl->m_Effects
                 .emplace(std::move(key), Impl::Effect{std::move(wave), std::move(samples)})
                 .second)
            throw std::runtime_error("duplicate audio cue");
    }

    void AudioDevice::SetAmbient(const std::filesystem::path& file, std::string_view digest,
                                 float gain)
    {
#if defined(_WIN32)
        m_Impl->m_Ambient.Reset();
        for (auto& voice : m_Impl->m_Voices)
            voice.m_Voice->DestroyVoice();
        m_Impl->m_Voices.clear();
#endif
        if (file.empty())
            return;
        auto source = OpenWave(file, digest);
#if defined(_WIN32)
        if (m_Impl->m_Device)
            m_Impl->m_Ambient = Ant::MakeUnique<StreamingVoice>(
                *m_Impl->m_Device.Get(), std::move(source), std::clamp(gain, 0.0f, 1.0f),
                m_Impl->m_Bytes, m_Impl->m_Loops);
#else
        (void)gain;
#endif
    }

    void AudioDevice::Play(std::string_view key, std::optional<Vector3> position, float gain,
                           float range)
    {
        const auto found = m_Impl->m_Effects.find(key);
        if (found == m_Impl->m_Effects.end())
            throw std::runtime_error("unknown sound cue");
#if defined(_WIN32)
        if (!m_Impl->m_Device || m_Impl->m_Paused)
            return;
        if (m_Impl->m_Voices.size() >= 16)
        {
            m_Impl->m_Voices.front().m_Voice->DestroyVoice();
            m_Impl->m_Voices.erase(m_Impl->m_Voices.begin());
        }
        const auto format = Format(found->second.m_Wave);
        IXAudio2SourceVoice* voice = nullptr;
        Check(m_Impl->m_Device->CreateSourceVoice(&voice, &format), "create event voice");
        try
        {
            Impl::Voice active{voice, position, range};
            XAUDIO2_BUFFER buf{};
            buf.Flags = XAUDIO2_END_OF_STREAM;
            buf.pAudioData = found->second.m_Bytes.data();
            buf.AudioBytes = static_cast<UINT32>(found->second.m_Bytes.size());
            Check(voice->SetVolume(std::clamp(gain, 0.0f, 1.0f)), "cue gain");
            m_Impl->Pan(active);
            Check(voice->SubmitSourceBuffer(&buf), "queue cue");
            Check(voice->Start(), "start cue");
            m_Impl->m_Voices.push_back(active);
            ++m_Impl->m_Played;
        }
        catch (...)
        {
            voice->DestroyVoice();
            throw;
        }
#else
        (void)position;
        (void)gain;
        (void)range;
#endif
    }

    void AudioDevice::Update(const Vector3& listener, double yaw, bool paused, float volume)
    {
        m_Impl->m_Listener = listener;
        m_Impl->m_Yaw = yaw;
#if defined(_WIN32)
        if (m_Impl->m_Master)
        {
            if (m_Impl->m_Ambient)
                m_Impl->m_Ambient->Verify();
            if (m_Impl->m_Paused != paused)
            {
                if (paused)
                    m_Impl->m_Device->StopEngine();
                else
                    Check(m_Impl->m_Device->StartEngine(), "resume audio");
            }
            m_Impl->m_Master->SetVolume(std::clamp(volume, 0.0f, 1.0f));
            std::erase_if(m_Impl->m_Voices, [&](const Impl::Voice& v) {
                XAUDIO2_VOICE_STATE state{};
                v.m_Voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
                if (!state.BuffersQueued)
                {
                    v.m_Voice->DestroyVoice();
                    return true;
                }
                m_Impl->Pan(v);
                return false;
            });
        }
#endif
        m_Impl->m_Paused = paused;
        m_Impl->m_Volume = volume;
    }

    AudioPlaybackStats AudioDevice::GetStats() const noexcept
    {
        AudioPlaybackStats s{};
#if defined(_WIN32)
        s.m_bDevice = m_Impl->m_Master != nullptr;
        s.m_ActiveVoices = static_cast<std::uint32_t>(m_Impl->m_Voices.size());
#endif
        s.m_OneShots = m_Impl->m_Played;
        s.m_StreamBytes = m_Impl->m_Bytes.load();
        s.m_Loops = m_Impl->m_Loops.load();
        return s;
    }
} // namespace Ant::Audio
