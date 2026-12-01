#include "GameplayData.h"

#include "AssetId.h"
#include "GameplayClock.h"
#include "GameplaySession.h"
#include "IO/AtomicFileWriter.h"
#include "IO/NativeIoPath.h"
#include "RuntimePackage.h"
#include "Serialization/Json.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace Ant::Game::Private
{
    namespace
    {
        using Ant::Json::Value;
        using Ant::Json::ValueType;
        using Ant::Math::Vector3;

        const Value& RequireType(const Value& value, ValueType type)
        {
            if (value.GetType() != type)
                throw std::runtime_error("gameplay data has an unexpected JSON type");
            return value;
        }

        const Value& Require(const Value::Object& object, const char* key)
        {
            const auto found = object.find(key);
            if (found == object.end())
                throw std::runtime_error(std::string("missing gameplay field ") + key);
            return found->second;
        }

        Value ReadDocument(const std::filesystem::path& path, std::uintmax_t maxBytes)
        {
            const auto nativePath = Ant::Core::ToNativeIoPath(path);
            const auto size = std::filesystem::file_size(nativePath);
            if (size > maxBytes)
                throw std::runtime_error("gameplay file exceeds its size limit");
            std::ifstream stream(nativePath, std::ios::binary);
            std::string bytes(static_cast<std::size_t>(size), '\0');
            if (!stream || !stream.read(bytes.data(), static_cast<std::streamsize>(size)) ||
                stream.peek() != std::char_traits<char>::eof())
                throw std::runtime_error("could not read gameplay file");
            auto parsed = Ant::Json::Parse(bytes, "gameplay JSON");
            if (!parsed)
                throw std::runtime_error("invalid gameplay JSON at " + parsed.GetError().m_Path +
                                         ": " + parsed.GetError().m_Message);
            return std::move(parsed.GetValue());
        }

        int ReadInt(const Value& value, int minimum, int maximum)
        {
            const auto number = value.ReadInt();
            if (!number || number.GetValue() < minimum || number.GetValue() > maximum)
                throw std::runtime_error("gameplay integer is out of range");
            return number.GetValue();
        }

        double ReadNumber(const Value& value, double minimum, double maximum)
        {
            double result = 0;
            switch (value.GetType())
            {
            case ValueType::Number:
                result = value.GetNumber();
                break;
            case ValueType::Integer:
                result = static_cast<double>(value.GetInteger());
                break;
            case ValueType::UnsignedInteger:
                result = static_cast<double>(value.GetUnsignedInteger());
                break;
            default:
                throw std::runtime_error("gameplay field must be a number");
            }
            if (!std::isfinite(result) || result < minimum || result > maximum)
                throw std::runtime_error("gameplay number is out of range");
            return result;
        }

        double OptionalNumber(const Value::Object& object, const char* key, double fallback,
                              double minimum, double maximum)
        {
            const auto found = object.find(key);
            return found == object.end() ? fallback : ReadNumber(found->second, minimum, maximum);
        }

        Vector3 ReadVector(const Value& value, double minimum, double maximum)
        {
            const auto& coordinates = RequireType(value, ValueType::Array).GetArray();
            if (coordinates.size() != 3)
                throw std::runtime_error("gameplay vector needs three coordinates");
            return Vector3(ReadNumber(coordinates[0], minimum, maximum),
                           ReadNumber(coordinates[1], minimum, maximum),
                           ReadNumber(coordinates[2], minimum, maximum));
        }

        std::string ReadString(const Value& value)
        {
            auto text = RequireType(value, ValueType::String).GetString();
            if (text.empty() || text.find('\0') != std::string::npos)
                throw std::runtime_error("gameplay string must be nonempty and cannot contain NUL");
            return text;
        }

        GameplayInputBindings ReadInputBindings(const Value& value)
        {
            const auto& object = RequireType(value, ValueType::Object).GetObject();
            const std::map<std::string_view, GameplayBinding, std::less<>> actions{
                {"forward", GameplayBinding::Forward}, {"backward", GameplayBinding::Backward},
                {"left", GameplayBinding::Left}, {"right", GameplayBinding::Right},
                {"lookLeft", GameplayBinding::LookLeft}, {"lookRight", GameplayBinding::LookRight},
                {"interact", GameplayBinding::Interact}, {"pause", GameplayBinding::Pause},
                {"singleStep", GameplayBinding::SingleStep}, {"volumeUp", GameplayBinding::VolumeUp},
                {"volumeDown", GameplayBinding::VolumeDown},
            };
            GameplayInputBindings result;
            for (const auto& [name, entries] : object)
            {
                const auto found = actions.find(name);
                if (found == actions.end())
                    throw std::runtime_error("unknown gameplay input action " + name);
                (void)RequireType(entries, ValueType::Array);
                result.Clear(found->second);
            }
            for (const auto& [name, entries] : object)
            {
                for (const auto& entry : entries.GetArray())
                {
                    const auto input = ReadString(entry);
                    if (!result.Bind(actions.at(name), input))
                        throw std::runtime_error("unsupported or conflicting input " + input + " for " + name);
                }
            }
            return result;
        }

        Ant::Scene::SceneObjectId ReadActor(const Value& value)
        {
            const auto id = Ant::Scene::SceneObjectId::Parse(ReadString(value));
            if (!id)
                throw std::runtime_error("invalid gameplay actor ID");
            return id.GetValue();
        }

        std::string ReadScene(const Value& value)
        {
            const auto id = Ant::Asset::AssetId::Parse(ReadString(value));
            if (!id || !id.GetValue().IsPersistent())
                throw std::runtime_error("invalid gameplay scene ID");
            return id.GetValue().ToString();
        }

        CollisionKind ReadKind(const Value& value)
        {
            const auto kind = ReadString(value);
            if (kind == "block")
                return CollisionKind::Block;
            if (kind == "trigger")
                return CollisionKind::Trigger;
            if (kind == "interact")
                return CollisionKind::Interact;
            throw std::runtime_error("unknown gameplay collider kind " + kind);
        }

        void WriteDocument(const std::filesystem::path& path, const Value& document)
        {
            const auto target = std::filesystem::absolute(path);
            const auto directory = target.parent_path();
            const auto records = directory / ".ant-atomic";
            std::filesystem::create_directories(Ant::Core::ToNativeIoPath(records));
            const auto bytes = Ant::Json::Write(document, false) + '\n';
            const auto operation = std::filesystem::exists(Ant::Core::ToNativeIoPath(target))
                                       ? Ant::IO::AtomicFileOperation::ReplaceExisting
                                       : Ant::IO::AtomicFileOperation::InstallIfAbsent;
            const auto result = Ant::IO::AtomicFileWriter::Write({
                .m_TargetPath = target,
                .m_RecordDirectory = records,
                .m_Content = bytes,
                .m_Operation = operation,
                .m_Validator =
                    [&](std::string_view contents) {
                        return contents == bytes
                                   ? Ant::Status::Success()
                                   : Ant::Status::Failure("gameplay readback differs");
                    },
            });
            if (!result.m_Result.IsCommitted())
                throw std::runtime_error("could not commit gameplay file: " +
                                         result.m_Result.m_Reason);
        }
    } // namespace

    static GameplayConfiguration ParseGameplayDefinition(const Ant::Json::Value& document)
    {
        const auto& root = RequireType(document, ValueType::Object).GetObject();
        (void)ReadInt(Require(root, "version"), 1, 1);
        GameplayConfiguration config;
        auto& scenes = config.m_Scenes;
        if (const auto input = root.find("input"); input != root.end())
            config.m_Input = ReadInputBindings(input->second);
        if (const auto slot = root.find("saveSlot"); slot != root.end())
        {
            config.m_SaveSlot = ReadString(slot->second);
            if (config.m_SaveSlot.size() > 64 ||
                config.m_SaveSlot.find_first_not_of(
                    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-") !=
                    std::string::npos)
                throw std::runtime_error("gameplay saveSlot must be a simple directory name");
        }
        for (const auto& entry : RequireType(Require(root, "scenes"), ValueType::Array).GetArray())
        {
            const auto& object = RequireType(entry, ValueType::Object).GetObject();
            GameplayScene scene;
            scene.m_Player = ReadActor(Require(object, "player"));
            scene.m_Camera = ReadActor(Require(object, "camera"));
            auto& settings = scene.m_Settings;
            settings.m_EyeHeight =
                OptionalNumber(object, "eyeHeight", settings.m_EyeHeight, 0.1, 10);
            settings.m_WalkSpeed = OptionalNumber(object, "speed", settings.m_WalkSpeed, 0.1, 30);
            settings.m_Radius = OptionalNumber(object, "radius", settings.m_Radius, 0.05, 5);
            settings.m_Height =
                OptionalNumber(object, "height", settings.m_Height, settings.m_Radius * 2, 10);
            settings.m_StepHeight =
                OptionalNumber(object, "stepHeight", settings.m_StepHeight, 0, 1);
            settings.m_InteractionDistance = OptionalNumber(
                object, "interactionDistance", settings.m_InteractionDistance, 0.1, 20);
            settings.m_Yaw = OptionalNumber(object, "yaw", settings.m_Yaw, -360, 360);
            settings.m_Pitch = OptionalNumber(object, "pitch", settings.m_Pitch, -85, 85);
            if (settings.m_Radius * 2 > settings.m_Height ||
                settings.m_EyeHeight > settings.m_Height || scene.m_Player == scene.m_Camera)
                throw std::runtime_error("invalid gameplay player capsule or camera");
            for (const auto& collider :
                 RequireType(Require(object, "colliders"), ValueType::Array).GetArray())
            {
                const auto& fields = RequireType(collider, ValueType::Object).GetObject();
                scene.m_Colliders.push_back(
                    {ReadActor(Require(fields, "actor")), ReadKind(Require(fields, "kind")),
                     ReadVector(Require(fields, "center"), -1e6, 1e6),
                     ReadVector(Require(fields, "halfExtents"), 0.001, 1e6)});
            }
            for (const auto& component :
                 RequireType(Require(object, "components"), ValueType::Array).GetArray())
            {
                const auto& fields = RequireType(component, ValueType::Object).GetObject();
                const auto& args = RequireType(Require(fields, "args"), ValueType::Object);
                scene.m_Components.push_back({ReadActor(Require(fields, "actor")),
                                              ReadString(Require(fields, "type")),
                                              Ant::Json::Write(args, false)});
            }
            if (!scenes.emplace(ReadScene(Require(object, "id")), std::move(scene)).second)
                throw std::runtime_error("duplicate gameplay scene ID");
        }
        if (scenes.empty())
            throw std::runtime_error("gameplay config has no scenes");
        if (config.m_SaveSlot.empty())
            config.m_SaveSlot = scenes.begin()->first;
        return config;
    }

    GameplayConfiguration ReadGameplayConfig(const std::filesystem::path& path)
    {
        return ParseGameplayDefinition(ReadDocument(path, 8 * 1024 * 1024));
    }

    GameplayConfiguration ReadVerifiedGameplayConfig(std::string_view bytes)
    {
        if (bytes.size() > 8 * 1024 * 1024) throw std::runtime_error("gameplay configuration exceeds size limit");
        auto parsed = Ant::Json::Parse(bytes, "verified gameplay definition");
        if (!parsed) throw std::runtime_error("invalid gameplay definition at " + parsed.GetError().m_Path);
        return ParseGameplayDefinition(parsed.GetValue());
    }

    std::filesystem::path DefaultSavePath(std::string_view slot)
    {
#if defined(_WIN32)
        wchar_t* directory = nullptr;
        const auto error = _wdupenv_s(&directory, nullptr, L"LOCALAPPDATA");
        const std::unique_ptr<wchar_t, decltype(&std::free)> ownedDirectory(directory, &std::free);
        if (error == 0 && directory && *directory)
            return std::filesystem::path(directory) / "AntEngine" / std::string(slot) / "save.json";
#else
        const char* directory = std::getenv("XDG_STATE_HOME");
        if (directory && *directory)
            return std::filesystem::path(directory) / "AntEngine" / std::string(slot) / "save.json";
#endif
        return {};
    }

    GameplayUserSettings ReadGameplayUserSettings(const std::filesystem::path& path)
    {
        if (!std::filesystem::exists(Ant::Core::ToNativeIoPath(path)))
            return {};
        const auto document = ReadDocument(path, 64 * 1024);
        const auto& root = RequireType(document, ValueType::Object).GetObject();
        (void)ReadInt(Require(root, "version"), 1, 1);
        return {ReadNumber(Require(root, "volume"), 0, 1)};
    }

    void WriteGameplayUserSettings(const std::filesystem::path& path, const GameplayUserSettings& settings)
    {
        WriteDocument(path, Value::FromObject({
            {"version", Value::FromInt64(1)}, {"volume", Value::FromDouble(settings.m_Volume)}
        }));
    }

    GameplaySave ReadGameplaySave(const std::filesystem::path& path, const SceneDefinitions& scenes)
    {
        const auto document = ReadDocument(path, 1 * 1024 * 1024);
        const auto& root = RequireType(document, ValueType::Object).GetObject();
        const int version = ReadInt(Require(root, "version"), 1, 2);
        GameplaySave save;
        save.m_Scene = ReadScene(Require(root, "scene"));
        const auto scene = scenes.find(save.m_Scene);
        if (scene == scenes.end())
            throw std::runtime_error("saved gameplay scene is not in this project");
        save.m_Position = ReadVector(Require(root, "position"), -1e9, 1e9);
        save.m_Player = version == 1 ? scene->second.m_Player : ReadActor(Require(root, "player"));
        if (save.m_Player != scene->second.m_Player)
            throw std::runtime_error("saved player ID does not match the scene");
        save.m_Yaw = version == 1 ? scene->second.m_Settings.m_Yaw
                                  : ReadNumber(Require(root, "yaw"), -360, 360);
        save.m_Pitch = version == 1 ? scene->second.m_Settings.m_Pitch
                                    : ReadNumber(Require(root, "pitch"), -85, 85);
        const auto& flags =
            RequireType(Require(root, version == 1 ? "flags" : "state"), ValueType::Object)
                .GetObject();
        for (const auto& [key, value] : flags)
            save.m_Flags.emplace(key, RequireType(value, ValueType::Bool).GetBool());
        return save;
    }

    void WriteGameplaySave(const std::filesystem::path& path, const GameplaySave& save)
    {
        Value::Object flags;
        for (const auto& [key, value] : save.m_Flags)
            flags.emplace(key, Value::FromBool(value));
        const auto p = save.m_Position;
        WriteDocument(
            path,
            Value::FromObject({
                {"version", Value::FromInt64(2)},
                {"scene", Value::FromString(save.m_Scene)},
                {"player", Value::FromString(save.m_Player.ToString())},
                {"position", Value::FromArray({Value::FromDouble(p.X()), Value::FromDouble(p.Y()),
                                               Value::FromDouble(p.Z())})},
                {"yaw", Value::FromDouble(save.m_Yaw)},
                {"pitch", Value::FromDouble(save.m_Pitch)},
                {"state", Value::FromObject(std::move(flags))},
            }));
    }

    std::vector<GameplayActions> ReadGameplayRecording(const std::filesystem::path& path)
    {
        const auto document = ReadDocument(path, 32 * 1024 * 1024);
        const auto& root = RequireType(document, ValueType::Object).GetObject();
        (void)ReadInt(Require(root, "version"), 1, 1);
        (void)ReadInt(Require(root, "simulationHz"), GameplayClock::SimulationsPerSecond,
                      GameplayClock::SimulationsPerSecond);
        std::vector<GameplayActions> result;
        for (const auto& frame : RequireType(Require(root, "frames"), ValueType::Array).GetArray())
        {
            const auto& values = RequireType(frame, ValueType::Array).GetArray();
            if (values.size() != 5)
                throw std::runtime_error("gameplay action frame needs five values");
            result.push_back({ReadInt(values[0], -1, 1), ReadInt(values[1], -1, 1),
                              ReadInt(values[2], -32768, 32767), ReadInt(values[3], -32768, 32767),
                              RequireType(values[4], ValueType::Bool).GetBool()});
        }
        if (result.empty())
            throw std::runtime_error("gameplay recording has no fixed steps");
        return result;
    }

    void WriteGameplayRecording(const std::filesystem::path& path,
                                const std::vector<GameplayActions>& frames)
    {
        Value::Array recorded;
        recorded.reserve(frames.size());
        for (const auto& frame : frames)
        {
            recorded.push_back(Value::FromArray(
                {Value::FromInt64(frame.m_MoveForward), Value::FromInt64(frame.m_MoveRight),
                 Value::FromInt64(frame.m_LookX), Value::FromInt64(frame.m_LookY),
                 Value::FromBool(frame.m_bInteract)}));
        }
        WriteDocument(path,
                      Value::FromObject({
                          {"version", Value::FromInt64(1)},
                          {"simulationHz", Value::FromInt64(GameplayClock::SimulationsPerSecond)},
                          {"frames", Value::FromArray(std::move(recorded))},
                      }));
    }
} // namespace Ant::Game::Private

namespace Ant::Game
{
    void ValidateGameplayConfiguration(const std::filesystem::path& packageRoot)
    {
        (void)Private::ReadGameplayConfig(ResolveRuntimeFile(packageRoot, GameplayConfigPath));
    }

    GameplayModuleFiles ReadGameplayModuleFiles(const std::filesystem::path& packageRoot)
    {
        const auto config = Private::ReadDocument(
            ResolveRuntimeFile(packageRoot, GameplayConfigPath), 8 * 1024 * 1024);
        const auto& root = Private::RequireType(config, Ant::Json::ValueType::Object).GetObject();
        std::string assembly;
        if (const auto declared = root.find("assembly"); declared != root.end())
        {
            assembly = Private::ReadString(declared->second);
        }
        else
        {
            for (const auto& file : std::filesystem::directory_iterator(packageRoot / "Game"))
            {
                if (file.path().extension() != ".dll" || !file.is_regular_file())
                    continue;
                auto configuration = file.path();
                configuration.replace_extension(".runtimeconfig.json");
                if (!std::filesystem::is_regular_file(configuration))
                    continue;
                if (!assembly.empty())
                    throw std::runtime_error("gameplay config must declare an assembly when "
                                             "multiple modules are staged");
                assembly = "Game/" + file.path().filename().string();
            }
        }
        if (!assembly.starts_with("Game/") || !assembly.ends_with(".dll"))
            throw std::runtime_error("gameplay assembly must be a DLL under Game/");
        const auto basename = assembly.substr(0, assembly.size() - 4);
        return {assembly, basename + ".runtimeconfig.json", basename + ".deps.json"};
    }
} // namespace Ant::Game
