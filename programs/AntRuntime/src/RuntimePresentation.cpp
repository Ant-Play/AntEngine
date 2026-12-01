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
        };

        void Open(const std::filesystem::path& root, const RuntimeManifest& manifest,
                  Ant::Application::IWindow* window)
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
                       Field(v, "objective", ValueType::String).GetString(),
                       Field(v, "ambient", ValueType::String).GetString(), Number(v, "gain", 0, 1)};
                if (!m_Files.contains(z.m_Ambient) ||
                    !m_Zones.emplace(Field(v, "scene", ValueType::String).GetString(), std::move(z))
                         .second)
                    throw std::runtime_error("invalid area or ambient file in presentation");
            }
            m_Audio = Ant::MakeUnique<Ant::Audio::AudioDevice>();
            for (const auto& v : Field(doc, "cues", ValueType::Array).GetArray())
            {
                auto event = Field(v, "event", ValueType::String).GetString();
                Cue c{Field(v, "file", ValueType::String).GetString(),
                      Field(v, "notice", ValueType::String).GetString(),
                      Field(v, "objective", ValueType::String).GetString(), Number(v, "gain", 0, 1),
                      Number(v, "range", 0.01f, 10000)};
                if (v.GetObject().contains("useValue"))
                    c.m_UseValue = Field(v, "useValue", ValueType::Bool).GetBool();
                const auto& file = m_Files.at(c.m_File);
                m_Audio->RegisterEffect(event, ResolveRuntimeFile(root, file.m_Path),
                                        file.m_Sha256);
                if (!m_Cues.emplace(std::move(event), std::move(c)).second)
                    throw std::runtime_error("duplicate presentation cue");
            }
            m_Hud.Initialize(window);
            m_Enabled = true;
        }

        void Update(const GameplaySession& game)
        {
            if (!m_Enabled)
                return;
            const auto snapshot = game.GetSnapshot();
            const auto& zone = m_Zones.at(snapshot.m_Scene);
            if (snapshot.m_Scene != m_Scene)
            {
                const auto& file = m_Files.at(zone.m_Ambient);
                m_Audio->SetAmbient(ResolveRuntimeFile(m_Root, file.m_Path), file.m_Sha256,
                                    zone.m_Gain);
                m_Scene = snapshot.m_Scene;
                m_Objective = zone.m_Objective;
                m_Notice.clear();
                ++m_AreaChanges;
            }
            m_Audio->Update(snapshot.m_Position, snapshot.m_Yaw * 0.017453292519943295,
                            game.IsPaused(), static_cast<float>(game.GetVolume()));
            const auto now = std::chrono::steady_clock::now();
            for (const auto& event : game.GetEvents())
            {
                const auto it = m_Cues.find(event.m_Name);
                if (it == m_Cues.end())
                    continue;
                const auto& cue = it->second;
                m_Audio->Play(event.m_Name, event.m_Position, cue.m_Gain, cue.m_Range);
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
            m_Hud.Draw(zone.m_Title, m_Objective, game.GetPrompt(), m_Notice, game.IsPaused(),
                       static_cast<float>(game.GetVolume()));
            m_Stats = m_Audio->GetStats();
            m_Draws = m_Hud.DrawCount();
        }

        bool m_Enabled = false;
        std::filesystem::path m_Root;
        std::map<std::string, RuntimeFile, std::less<>> m_Files;
        std::map<std::string, Zone, std::less<>> m_Zones;
        std::map<std::string, Cue, std::less<>> m_Cues;
        std::map<std::string, std::uint64_t> m_EventCounts;
        std::string m_Scene, m_Objective, m_Notice;
        std::chrono::steady_clock::time_point m_Expiry{};
        std::uint64_t m_Draws = 0, m_AreaChanges = 0;
        Ant::Audio::AudioPlaybackStats m_Stats{};
        Ant::UniquePtr<Ant::Audio::AudioDevice> m_Audio;
        RuntimeHud m_Hud;
    };

    RuntimePresentation::RuntimePresentation() : m_Impl(Ant::MakeUnique<Impl>()) {}
    RuntimePresentation::~RuntimePresentation() = default;
    Ant::Status RuntimePresentation::Initialize(const std::filesystem::path& root,
                                                const RuntimeManifest& manifest,
                                                Ant::Application::IWindow* window)
    {
        try
        {
            m_Impl->Open(root, manifest, window);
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
                                  {"areaChanges", Value::FromUInt64(m_Impl->m_AreaChanges)},
                                  {"audioDevice", Value::FromBool(m_Impl->m_Stats.m_bDevice)},
                                  {"oneShots", Value::FromUInt64(m_Impl->m_Stats.m_OneShots)},
                                  {"streamBytes", Value::FromUInt64(m_Impl->m_Stats.m_StreamBytes)},
                                  {"streamLoops", Value::FromUInt64(m_Impl->m_Stats.m_Loops)},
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
