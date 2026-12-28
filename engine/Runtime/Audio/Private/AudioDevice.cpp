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
#include <xaudio2fx.h>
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
            StreamingVoice(IXAudio2& device, const XAUDIO2_VOICE_SENDS* sends, Wave&& source, float gain, std::atomic_uint64_t& bytes,
                           std::atomic_uint64_t& loops)
                : m_Source(std::move(source)), m_Bytes(bytes), m_Loops(loops)
            {
                const auto format = Format(m_Source);
                m_Wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                if (!m_Wake)
                    throw std::runtime_error("cannot create audio stream signal");
                try
                {
                    Check(device.CreateSourceVoice(&m_Voice, &format, 0, 1.0f, this, sends),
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
            void Gain(float gain) { Check(m_Voice->SetVolume(gain),"ambient bus"); }
            std::uint64_t Samples() const
            {
                XAUDIO2_VOICE_STATE playback{};
                m_Voice->GetState(&playback);
                return playback.SamplesPlayed;
            }
            std::uint64_t Starves() const { return m_Starved.load(); }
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
            void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32 required) override
            {
                if (required && m_Primed.load() && !m_Stop.load()) ++m_Starved;
            }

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
                    m_Primed.store(true);
                    slot = (slot + 1) % m_Blocks.size();
                }
            }
            Wave m_Source;
            std::atomic_uint64_t& m_Bytes;
            std::atomic_uint64_t& m_Loops;
            std::array<std::array<BYTE, 8192>, 3> m_Blocks{};
            IXAudio2SourceVoice* m_Voice = nullptr;
            HANDLE m_Wake = nullptr;
            std::atomic_bool m_Stop = false, m_Failed = false, m_Primed = false;
            std::atomic_uint64_t m_Starved=0;
            std::thread m_Thread;
        };
#endif
    } // namespace

    struct AudioDevice::Impl
#if defined(_WIN32)
        final : IXAudio2EngineCallback
#endif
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
        AudioPlaybackStats m_Counters;
        std::filesystem::path m_AmbientFile;
        std::string m_AmbientDigest;
        float m_AmbientGain=0;
#if defined(_WIN32)
        struct Voice
        {
            IXAudio2SourceVoice* m_Voice;
            std::optional<Vector3> m_Emitter;
            float m_Range;
            float m_Gain;
            MixBus m_Bus;
            int m_Priority;
            std::string m_Owner;
        };
        Microsoft::WRL::ComPtr<IXAudio2> m_Device;
        IXAudio2MasteringVoice* m_Master = nullptr;
        IXAudio2SubmixVoice* m_Meter = nullptr;
        XAUDIO2_SEND_DESCRIPTOR m_Output{};
        XAUDIO2_VOICE_SENDS m_Sends{};
        bool m_MeterRequested=false;
        const XAUDIO2_VOICE_SENDS* Sends() const noexcept { return m_Meter ? &m_Sends : nullptr; }
        void EnableMeter() noexcept
        {
            m_MeterRequested=true;
            Microsoft::WRL::ComPtr<IUnknown> meter;
            if (!m_Device || FAILED(XAudio2CreateVolumeMeter(meter.GetAddressOf()))) return;
            XAUDIO2_EFFECT_DESCRIPTOR fx{meter.Get(), TRUE, 2};
            const XAUDIO2_EFFECT_CHAIN chain{1, &fx};
            if (SUCCEEDED(m_Device->CreateSubmixVoice(&m_Meter,2,48000,0,0,nullptr,&chain)))
            {
                m_Output={0,m_Meter};
                m_Sends={1,&m_Output};
            }
        }
        Ant::UniquePtr<StreamingVoice> m_Ambient;
        std::vector<Voice> m_Voices;
        bool m_Uninitialize = false;
        std::atomic<bool> m_Reopen=false;
        bool m_Registered=false;
        void STDMETHODCALLTYPE OnProcessingPassStart() override {}
        void STDMETHODCALLTYPE OnProcessingPassEnd() override {}
        void STDMETHODCALLTYPE OnCriticalError(HRESULT) override { m_Reopen.store(true); }
        Impl()
        {
            m_Uninitialize = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            if (SUCCEEDED(XAudio2Create(&m_Device)) &&
                FAILED(m_Device->CreateMasteringVoice(&m_Master, 2, 48000)))
                m_Device.Reset();
            if (m_Device) m_Registered=SUCCEEDED(m_Device->RegisterForCallbacks(this));
            m_Voices.reserve(16);
        }
        ~Impl()
        {
            if (m_Device && m_Registered) m_Device->UnregisterForCallbacks(this);
            m_Ambient.Reset();
            for (auto& v : m_Voices)
                v.m_Voice->DestroyVoice();
            if (m_Meter) m_Meter->DestroyVoice();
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
            Check(voice.m_Voice->SetOutputMatrix(m_Meter ? static_cast<IXAudio2Voice*>(m_Meter) : m_Master, 1, 2, gains.data()), "spatial audio");
        }
#endif
    };

    AudioDevice::AudioDevice(bool meter) : m_Impl(Ant::MakeUnique<Impl>())
    {
#if defined(_WIN32)
        if (meter) m_Impl->EnableMeter();
#else
        (void)meter;
#endif
    }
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
        if (m_Impl->m_Ambient)
        {
            m_Impl->m_Counters.m_StreamSamples+=m_Impl->m_Ambient->Samples();
            m_Impl->m_Counters.m_Starved+=m_Impl->m_Ambient->Starves();
        }
        m_Impl->m_AmbientFile=file;
        m_Impl->m_AmbientDigest=digest;
        m_Impl->m_AmbientGain=std::clamp(gain,0.f,1.f);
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
                *m_Impl->m_Device.Get(), m_Impl->Sends(), std::move(source), m_Impl->m_AmbientGain*float(m_Impl->m_Counters.m_Gains[0]),
                m_Impl->m_Bytes, m_Impl->m_Loops);
#else
        (void)gain;
#endif
    }

    void AudioDevice::Play(std::string_view key, std::optional<Vector3> position, float gain,
                           float range, MixBus bus, int priority, std::string owner)
    {
        const auto found = m_Impl->m_Effects.find(key);
        if (found == m_Impl->m_Effects.end())
            throw std::runtime_error("unknown sound cue");
#if defined(_WIN32)
        if (!m_Impl->m_Device || m_Impl->m_Paused)
            return;
        if (m_Impl->m_Voices.size() >= 16)
        {
            const auto victim=std::ranges::min_element(m_Impl->m_Voices,{},&Impl::Voice::m_Priority);
            if (victim->m_Priority>priority)
            {
                ++m_Impl->m_Counters.m_Declined;
                return;
            }
            victim->m_Voice->DestroyVoice();
            m_Impl->m_Voices.erase(victim);
            ++m_Impl->m_Counters.m_Stolen;
        }
        const auto format = Format(found->second.m_Wave);
        IXAudio2SourceVoice* voice = nullptr;
        Check(m_Impl->m_Device->CreateSourceVoice(&voice, &format, 0, XAUDIO2_DEFAULT_FREQ_RATIO, nullptr, m_Impl->Sends()), "create event voice");
        try
        {
            Impl::Voice active{voice, position, range,std::clamp(gain,0.f,1.f),bus,priority,std::move(owner)};
            XAUDIO2_BUFFER buf{};
            buf.Flags = XAUDIO2_END_OF_STREAM;
            buf.pAudioData = found->second.m_Bytes.data();
            buf.AudioBytes = static_cast<UINT32>(found->second.m_Bytes.size());
            Check(voice->SetVolume(active.m_Gain*float(m_Impl->m_Counters.m_Gains.at(static_cast<std::size_t>(bus)))), "cue gain");
            m_Impl->Pan(active);
            Check(voice->SubmitSourceBuffer(&buf), "queue cue");
            Check(voice->Start(), "start cue");
            m_Impl->m_Voices.push_back(std::move(active));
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

    void AudioDevice::SetGains(std::array<double,3> gains)
    {
        for (auto& value:gains)
        {
            if (!std::isfinite(value)) throw std::invalid_argument("non-finite bus volume");
            value=std::clamp(value,0.,1.);
        }
        if (gains==m_Impl->m_Counters.m_Gains) return;
        m_Impl->m_Counters.m_Gains=gains;
#if defined(_WIN32)
        if (m_Impl->m_Ambient) m_Impl->m_Ambient->Gain(m_Impl->m_AmbientGain*float(gains[0]));
        for (const auto& voice : m_Impl->m_Voices)
            Check(voice.m_Voice->SetVolume(voice.m_Gain*float(gains[static_cast<std::size_t>(voice.m_Bus)])),"cue bus");
#endif
    }

    void AudioDevice::TrackEmitters(const std::function<std::optional<Vector3>(std::string_view)>& resolve)
    {
#if defined(_WIN32)
        std::erase_if(m_Impl->m_Voices,[&](Impl::Voice& voice) {
            if (voice.m_Owner.empty()) return false;
            voice.m_Emitter=resolve(voice.m_Owner);
            if (voice.m_Emitter) return false;
            voice.m_Voice->DestroyVoice();
            ++m_Impl->m_Counters.m_StoppedEmitters;
            return true;
        });
#else
        (void)resolve;
#endif
    }

    void AudioDevice::Reopen()
    {
#if defined(_WIN32)
        // No engine calls inside XAudio's critical-error callback. Restore the current
        // mixer state on the game thread. One-shots are never replayed on device changes.
        const auto previous=GetStats();
        const auto ambient=m_Impl->m_AmbientFile;
        const auto digest=m_Impl->m_AmbientDigest;
        const auto gain=m_Impl->m_AmbientGain;
        const auto paused=m_Impl->m_Paused;
        const auto volume=m_Impl->m_Volume;
        auto next=Ant::MakeUnique<Impl>();
        if (m_Impl->m_MeterRequested) next->EnableMeter();
        next->m_Counters=previous;
        ++next->m_Counters.m_Restarts;
        next->m_Bytes=previous.m_StreamBytes;
        next->m_Loops=previous.m_Loops;
        next->m_Played=previous.m_OneShots;
        next->m_Effects=std::move(m_Impl->m_Effects);
        m_Impl=std::move(next);
        Update({},0,paused,volume);
        SetAmbient(ambient,digest,gain);
#endif
    }

    void AudioDevice::Update(const Vector3& listener, double yaw, bool paused, float volume)
    {
#if defined(_WIN32)
        if (m_Impl->m_Reopen.exchange(false)) Reopen();
#endif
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
        AudioPlaybackStats s=m_Impl->m_Counters;
#if defined(_WIN32)
        s.m_bDevice = m_Impl->m_Master != nullptr;
        s.m_Peak={};
        s.m_Rms={};
        s.m_bMetered=false;
        if (m_Impl->m_Meter)
        {
            XAUDIO2FX_VOLUMEMETER_LEVELS levels{s.m_Peak.data(),s.m_Rms.data(),2};
            s.m_bMetered=SUCCEEDED(m_Impl->m_Meter->GetEffectParameters(0,&levels,sizeof(levels)));
        }
        if (m_Impl->m_Ambient)
        {
            s.m_StreamSamples+=m_Impl->m_Ambient->Samples();
            s.m_Starved+=m_Impl->m_Ambient->Starves();
        }
        if (m_Impl->m_Device)
        {
            XAUDIO2_PERFORMANCE_DATA counters{};
            m_Impl->m_Device->GetPerformanceData(&counters);
            s.m_Glitches+=counters.GlitchesSinceEngineStarted;
        }
        s.m_ActiveVoices = static_cast<std::uint32_t>(m_Impl->m_Voices.size());
#endif
        s.m_OneShots = m_Impl->m_Played;
        s.m_StreamBytes = m_Impl->m_Bytes.load();
        s.m_Loops = m_Impl->m_Loops.load();
        return s;
    }
} // namespace Ant::Audio
