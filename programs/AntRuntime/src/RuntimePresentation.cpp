#include "RuntimePresentation.h"
#include "AudioDevice.h"
#include "GameplaySession.h"
#include "RuntimeHud.h"
#include "RuntimePackage.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <stdexcept>

namespace Ant::Game
{
    using Ant::Json::Value;
    using Ant::Json::ValueType;

    namespace
    {
        const Value& Field(const Value& record, std::string_view name, ValueType type)
        {
            if (record.GetType() == ValueType::Object)
            {
                const auto match = record.GetObject().find(name);
                if (match != record.GetObject().end() && match->second.GetType() == type)
                    return match->second;
            }
            throw std::runtime_error("invalid presentation field " + std::string(name));
        }

        float Number(const Value& record, std::string_view name, float minimum, float maximum)
        {
            const auto& value = record.GetObject().at(std::string(name));
            double number;
            switch (value.GetType())
            {
            case ValueType::Number:
                number = value.GetNumber();
                break;
            case ValueType::Integer:
                number = static_cast<double>(value.GetInteger());
                break;
            case ValueType::UnsignedInteger:
                number = static_cast<double>(value.GetUnsignedInteger());
                break;
            default:
                throw std::runtime_error("invalid numeric presentation field");
            }
            if (!std::isfinite(number) || number < minimum || number > maximum)
                throw std::runtime_error("presentation value out of range");
            return static_cast<float>(number);
        }
    } // namespace

    struct RuntimePresentation::Impl
    {
        struct Zone
        {
            std::string m_Title, m_Objective, m_Ambient;
            float m_Gain;
        };
        struct Cue
        {
            std::string m_File, m_Notice, m_Objective;
            float m_Gain, m_Range;
            bool m_UseValue = false;
            bool m_CapturePhoto = false;
            Ant::Audio::MixBus m_Bus = Ant::Audio::MixBus::Effects;
            int m_Priority = 50;
        };

        void Open(const std::filesystem::path& root, const RuntimeManifest& manifest,
                  Ant::Application::IWindow* window, std::uint32_t dpi, bool meter)
        {
            m_Root = root;
            for (const auto& file : manifest.m_Files)
                m_Files.emplace(file.m_Path, file);
            const auto spec = m_Files.find("Game/presentation.json");
            if (spec == m_Files.end())
                return;
            auto config =
                Ant::Json::Parse(ReadPackageFile(root, spec->second), "Game/presentation.json");
            if (!config)
                throw std::runtime_error("invalid presentation JSON at " +
                                         config.GetError().m_Path);
            const auto& doc = config.GetValue();
            const auto version = doc.GetObject().at("version").ReadInt();
            if (!version || version.GetValue() != 1)
                throw std::runtime_error("unsupported game presentation version");
            for (const auto& v : Field(doc, "zones", ValueType::Array).GetArray())
            {
                Zone z{Field(v, "title", ValueType::String).GetString(),
                       Field(v, "objective", ValueType::String).GetString(), {}, 0};
                if (v.GetObject().contains("ambient"))
                {
                    z.m_Ambient = Field(v, "ambient", ValueType::String).GetString();
                    z.m_Gain = Number(v, "gain", 0, 1);
                    if (z.m_Ambient.empty()) throw std::runtime_error("empty ambient file");
                }
                if ((!z.m_Ambient.empty() && !m_Files.contains(z.m_Ambient)) ||
                    !m_Zones.emplace(Field(v, "scene", ValueType::String).GetString(), std::move(z))
                         .second)
                    throw std::runtime_error("invalid area or ambient file in presentation");
            }
            const auto& cues = Field(doc, "cues", ValueType::Array).GetArray();
            // HUD-only projects should not require an audio stream or a playback device.
            if (!cues.empty() || std::ranges::any_of(m_Zones, [](const auto& zone) {
                return !zone.second.m_Ambient.empty();
            }))
                m_Audio = Ant::MakeUnique<Ant::Audio::AudioDevice>(meter);
            for (const auto& v : cues)
            {
                auto event = Field(v, "event", ValueType::String).GetString();
                Cue c{Field(v, "file", ValueType::String).GetString(),
                      Field(v, "notice", ValueType::String).GetString(),
                      Field(v, "objective", ValueType::String).GetString(), Number(v, "gain", 0, 1),
                      Number(v, "range", 0.01f, 10000)};
                if (v.GetObject().contains("bus"))
                {
                    const auto& bus=Field(v,"bus",ValueType::String).GetString();
                    if (bus=="interface") c.m_Bus=Ant::Audio::MixBus::Interface;
                    else if (bus!="effects") throw std::runtime_error("unknown cue bus "+bus);
                }
                if (v.GetObject().contains("priority")) c.m_Priority=static_cast<int>(Number(v,"priority",0,100));
                if (v.GetObject().contains("useValue"))
                    c.m_UseValue = Field(v, "useValue", ValueType::Bool).GetBool();
                if (v.GetObject().contains("capturePhoto"))
                    c.m_CapturePhoto = Field(v, "capturePhoto", ValueType::Bool).GetBool();
                const auto& file = m_Files.at(c.m_File);
                m_Audio->RegisterEffect(event, ResolveRuntimeFile(root, file.m_Path),
                                        file.m_Sha256);
                if (!m_Cues.emplace(std::move(event), std::move(c)).second)
                    throw std::runtime_error("duplicate presentation cue");
            }
            m_Hud.Initialize(window,doc.GetObject().contains("inFrameUI") &&
                Field(doc,"inFrameUI",ValueType::Bool).GetBool(),dpi,
                !doc.GetObject().contains("showReticle") || Field(doc,"showReticle",ValueType::Bool).GetBool());
            m_DpiOverride = dpi;
            m_Enabled = true;
        }

        void Update(const GameplaySession& game)
        {
            if (!m_Enabled)
                return;
            const auto snapshot = game.GetSnapshot();
            const auto activeZone = m_Zones.find(snapshot.m_Scene);
            if (activeZone == m_Zones.end())
                throw std::runtime_error("Game/presentation.json has no HUD zone for scene " + snapshot.m_Scene);
            const auto& zone = activeZone->second;
            if (m_Audio)
            {
                auto gains = game.GetUserControls().m_Gains;
                if (zone.m_Ambient.empty()) gains[static_cast<unsigned>(Ant::Audio::MixBus::Ambient)] = 0;
                m_Audio->SetGains(gains);
                m_Audio->TrackEmitters([&](std::string_view owner) { return game.GetEmitterPosition(owner); });
                m_Audio->Update(snapshot.m_Position, snapshot.m_Yaw * 0.017453292519943295,
                                game.IsPaused(), static_cast<float>(game.GetVolume()));
            }
            if (snapshot.m_Scene != m_Scene)
            {
                if (!zone.m_Ambient.empty())
                {
                    const auto& file = m_Files.at(zone.m_Ambient);
                    m_Audio->SetAmbient(ResolveRuntimeFile(m_Root, file.m_Path), file.m_Sha256,
                                        zone.m_Gain);
                }
                m_Scene = snapshot.m_Scene;
                m_Objective = zone.m_Objective;
                m_Notice.clear();
                ++m_AreaChanges;
            }
            const auto now = std::chrono::steady_clock::now();
            for (const auto& event : game.GetEvents())
            {
                if (event.m_Name=="InputAction" && event.m_Subject=="Inspect")
                    m_ShowObjective=!m_ShowObjective;
                const auto it = m_Cues.find(event.m_Name);
                if (it == m_Cues.end())
                    continue;
                const auto& cue = it->second;
                m_CapturePhoto |= cue.m_CapturePhoto;
                const bool spatial=cue.m_Bus==Ant::Audio::MixBus::Effects && event.m_Position.has_value();
                m_Audio->Play(event.m_Name, spatial?event.m_Position:std::nullopt, cue.m_Gain, cue.m_Range,
                              cue.m_Bus,cue.m_Priority,spatial?event.m_Subject:std::string{});
                if (!cue.m_Objective.empty())
                    m_Objective = cue.m_Objective;
                const auto& notice =
                    cue.m_UseValue && !event.m_Value.empty() ? event.m_Value : cue.m_Notice;
                if (!notice.empty())
                {
                    m_Notice = notice;
                    m_Expiry = now + std::chrono::milliseconds(2500);
                }
                ++m_EventCounts[event.m_Name];
            }
            if (now >= m_Expiry)
                m_Notice.clear();
            // Resolve the project text at display time so an active prompt reflects a new key immediately.
            const auto hints=[&](std::string_view source) {
                std::string text;
                while (!source.empty())
                {
                    const auto start=source.find('{');
                    if (start==source.npos) break;
                    text.append(source.substr(0,start));
                    source.remove_prefix(start);
                    const auto end=source.find('}');
                    if (end==source.npos) break;
                    if (auto binding=RebindableAction(source.substr(1,end-1)))
                        text+=game.GetBindingName(*binding);
                    else
                        text.append(source.substr(0,end+1));
                    source.remove_prefix(end+1);
                }
                text.append(source);
                return text;
            };
            m_Hud.Draw(m_ShowObjective?zone.m_Title:std::string_view{},
                       m_ShowObjective?hints(m_Objective):std::string{}, hints(game.GetPrompt()), hints(m_Notice), game.IsPaused(),
                       static_cast<float>(game.GetVolume()),game.GetMenu());
            if (m_Audio) m_Stats = m_Audio->GetStats();
            if (m_Stats.m_bMetered)
            {
                ++m_MeterReads;
                for (unsigned i=0;i<2;++i)
                {
                    m_MaxPeak[i]=std::max(m_MaxPeak[i],m_Stats.m_Peak[i]);
                    m_MaxRms[i]=std::max(m_MaxRms[i],m_Stats.m_Rms[i]);
                }
            }
            m_Draws = m_Hud.DrawCount();
            m_ChangedRows=m_Hud.UpdatedRows();
        }

        std::uint32_t m_DpiOverride = 0;
        std::uint64_t m_MeterReads = 0;
        std::array<float,2> m_MaxPeak{},m_MaxRms{};
        bool m_Enabled = false;
        bool m_ShowObjective = true;
        bool m_CapturePhoto = false;
        std::filesystem::path m_Root;
        std::map<std::string, RuntimeFile, std::less<>> m_Files;
        std::map<std::string, Zone, std::less<>> m_Zones;
        std::map<std::string, Cue, std::less<>> m_Cues;
        std::map<std::string, std::uint64_t> m_EventCounts;
        std::string m_Scene, m_Objective, m_Notice;
        std::chrono::steady_clock::time_point m_Expiry{};
        std::uint64_t m_Draws = 0, m_AreaChanges = 0, m_ChangedRows = 0;
        Ant::Audio::AudioPlaybackStats m_Stats{};
        Ant::UniquePtr<Ant::Audio::AudioDevice> m_Audio;
        RuntimeHud m_Hud;
    };

    RuntimePresentation::RuntimePresentation() : m_Impl(Ant::MakeUnique<Impl>()) {}
    RuntimePresentation::~RuntimePresentation() = default;
    Ant::Status RuntimePresentation::Initialize(const std::filesystem::path& root,
                                                const RuntimeManifest& manifest,
                                                Ant::Application::IWindow* window, std::uint32_t dpi, bool meter)
    {
        try
        {
            m_Impl->Open(root, manifest, window, dpi, meter);
            return Ant::Status::Success();
        }
        catch (const std::exception& e)
        {
            return Ant::Status::Failure(e.what());
        }
    }
    Ant::Status RuntimePresentation::Tick(const GameplaySession& game)
    {
        try
        {
            m_Impl->Update(game);
            return Ant::Status::Success();
        }
        catch (const std::exception& e)
        {
            return Ant::Status::Failure(e.what());
        }
    }
    HudSurface RuntimePresentation::Surface() const noexcept { return m_Impl->m_Hud.Surface(); }
    bool RuntimePresentation::TakePhotoRequest() noexcept
    {
        const bool result = m_Impl->m_CapturePhoto;
        m_Impl->m_CapturePhoto = false;
        return result;
    }

    Ant::Status RuntimePresentation::WriteCapture(const std::filesystem::path& file) const
    {
        return m_Impl->m_Hud.WriteCapture(file) ? Ant::Status::Success()
                                                : Ant::Status::Failure("HUD capture failed");
    }
    Value RuntimePresentation::Describe() const
    {
        Value::Object events;
        for (const auto& [name, count] : m_Impl->m_EventCounts)
            events.emplace(name, Value::FromUInt64(count));
        return Value::FromObject({{"version", Value::FromInt64(1)},
                                  {"scene", Value::FromString(m_Impl->m_Scene)},
                                  {"hudDraws", Value::FromUInt64(m_Impl->m_Draws)},
                                  {"dpiOverride", Value::FromUInt64(m_Impl->m_DpiOverride)},
                                  {"hudUpdatedRows", Value::FromUInt64(m_Impl->m_ChangedRows)},
                                  {"areaChanges", Value::FromUInt64(m_Impl->m_AreaChanges)},
                                  {"meterReads",Value::FromUInt64(m_Impl->m_MeterReads)},
                                  {"mixPeak",Value::FromArray({Value::FromDouble(m_Impl->m_MaxPeak[0]),
                                      Value::FromDouble(m_Impl->m_MaxPeak[1])})},
                                  {"mixMaxRms",Value::FromArray({Value::FromDouble(m_Impl->m_MaxRms[0]),
                                      Value::FromDouble(m_Impl->m_MaxRms[1])})},
                                  {"audioDevice", Value::FromBool(m_Impl->m_Stats.m_bDevice)},
                                  {"oneShots", Value::FromUInt64(m_Impl->m_Stats.m_OneShots)},
                                  {"streamBytes", Value::FromUInt64(m_Impl->m_Stats.m_StreamBytes)},
                                  {"streamLoops", Value::FromUInt64(m_Impl->m_Stats.m_Loops)},
                                  {"clockSamples",Value::FromUInt64(m_Impl->m_Stats.m_StreamSamples)},
                                  {"activeVoices",Value::FromUInt64(m_Impl->m_Stats.m_ActiveVoices)},
                                  {"underrunPasses",Value::FromUInt64(m_Impl->m_Stats.m_Starved)},
                                  {"glitches",Value::FromUInt64(m_Impl->m_Stats.m_Glitches)},
                                  {"deviceReopens",Value::FromUInt64(m_Impl->m_Stats.m_Restarts)},
                                  {"voicesStolen",Value::FromUInt64(m_Impl->m_Stats.m_Stolen)},
                                  {"voicesDeclined",Value::FromUInt64(m_Impl->m_Stats.m_Declined)},
                                  {"retiredEmitters",Value::FromUInt64(m_Impl->m_Stats.m_StoppedEmitters)},
                                  {"gains", Value::FromArray({Value::FromDouble(m_Impl->m_Stats.m_Gains[0]),
                                      Value::FromDouble(m_Impl->m_Stats.m_Gains[1]),
                                      Value::FromDouble(m_Impl->m_Stats.m_Gains[2])})},
                                  {"events", Value::FromObject(std::move(events))}});
    }
    void RuntimePresentation::Shutdown() noexcept
    {
        if (m_Impl->m_Audio)
            m_Impl->m_Stats = m_Impl->m_Audio->GetStats();
        m_Impl->m_Audio.Reset();
        m_Impl->m_Hud.Shutdown();
    }
} // namespace Ant::Game
