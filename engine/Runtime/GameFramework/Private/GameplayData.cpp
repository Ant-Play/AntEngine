#include "GameplayData.h"

#include "AssetId.h"
#include "GameplayClock.h"
#include "GameplaySession.h"
#include "IO/AtomicFileWriter.h"
#include "IO/NativeIoPath.h"
#include "RuntimePackage.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <tuple>
#include <stdexcept>

namespace Ant::Game::Private
{
    namespace
    {
        using Ant::Json::Value;
        using Ant::Json::ValueType;
        using Ant::Math::Vector3;
        constexpr std::uintmax_t MaxSaveBytes = 16 * 1024 * 1024;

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
                {"jump", GameplayBinding::Jump}, {"sprint", GameplayBinding::Sprint},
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

        void WriteDocument(const std::filesystem::path& path, const Value& document,
                           std::uintmax_t maxBytes = std::numeric_limits<std::uintmax_t>::max())
        {
            const auto bytes = Ant::Json::Write(document, false) + '\n';
            if (bytes.size() > maxBytes)
                throw std::runtime_error("gameplay file exceeds its size limit");
            const auto target = std::filesystem::absolute(path);
            const auto directory = target.parent_path();
            const auto records = directory / ".ant-atomic";
            std::filesystem::create_directories(Ant::Core::ToNativeIoPath(records));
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

    MotionSources ReadMotionSources(const std::filesystem::path& folder, const std::vector<std::string>& skins)
    {
        using namespace Ant::Asset;
        const auto load = [&](const std::string& name, std::string_view extension) {
            if (!name.ends_with(extension) || name.size() > 128 || name.find("..") != std::string::npos ||
                name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") != std::string::npos)
                throw std::runtime_error("invalid motion asset name " + name);
            auto doc = ReadDocument(ResolveRuntimeFile(folder,"Motion/"+name), 8*1024*1024);
            const auto& obj = RequireType(doc, ValueType::Object).GetObject();
            (void)ReadInt(Require(obj,"version"),1,1);
            return doc;
        };
        MotionSources sources;
        for (const auto& file : skins)
        try
        {
            const auto binding = load(file,".antskin");
            const auto& link = binding.GetObject();
            const auto mesh = ReadString(Require(link,"mesh"));
            const auto rig = ReadString(Require(link,"skeleton"));
            const auto skeleton = load(rig,".antskeleton");
            const auto& bones = RequireType(Require(skeleton.GetObject(),"joints"),ValueType::Array).GetArray();
            if (bones.empty() || bones.size()>MaxMeshJoints || sources.contains(mesh))
                throw std::runtime_error("invalid joint count or duplicate skin binding");
            auto& source = sources[mesh];
            auto& motion = source.m_Motion;
            motion.m_bLockPlanarRoot = RequireType(Require(link,"lockRoot"),ValueType::Bool).GetBool();
            motion.m_Rate = OptionalNumber(link,"rate",1,.01,8);
            const auto& aliases=RequireType(Require(link,"aliases"),ValueType::Object).GetObject();
            std::map<std::string,std::size_t> indices, clips;
            std::set<std::string> targets;
            for (const auto& item : bones)
            {
                const auto& bone=RequireType(item,ValueType::Object).GetObject();
                const auto name=ReadString(Require(bone,"name"));
                const auto& data=RequireType(Require(bone,"bind"),ValueType::Array).GetArray();
                const auto mapped=aliases.contains(name) ? ReadString(aliases.at(name)) : name;
                if (!indices.emplace(name,source.m_Rig.size()).second || !targets.insert(mapped).second ||
                    data.size()!=10) throw std::runtime_error("duplicate or malformed joint " + name);
                const auto number=[&](int i) { return ReadNumber(data[i],-1e5,1e5); };
                const Ant::Math::Quaternion q(number(3),number(4),number(5),number(6));
                if (!q.IsNormalized(1e-4)) throw std::runtime_error("non-unit bind rotation " + name);
                MeshJoint joint;
                joint.m_Name=mapped;
                joint.m_Parent=ReadInt(Require(bone,"parent"),-1,static_cast<int>(source.m_Rig.size())-1);
                joint.m_LocalBind=Ant::Math::Transform({number(0),number(1),number(2)},q.Normalized(),
                                                        {number(7),number(8),number(9)});
                source.m_Rig.push_back(std::move(joint));
            }
            for (const auto& [name,target] : aliases)
                if (!indices.contains(name)) throw std::runtime_error("unknown source joint " + name);
            const auto jointIndex=[&](const Value& value) {
                const auto name=ReadString(value);
                if (!indices.contains(name)) throw std::runtime_error("unknown motion joint " + name);
                return indices.at(name);
            };
            motion.m_Root=jointIndex(Require(link,"root"));
            for (const auto& path : RequireType(Require(link,"clips"),ValueType::Array).GetArray())
            {
                const auto doc=load(ReadString(path),".antclip");
                const auto& obj=doc.GetObject();
                MeshAnimationClip clip;
                clip.m_Name=ReadString(Require(obj,"name"));
                clip.m_Duration=ReadNumber(Require(obj,"duration"),.001,86400);
                if (ReadString(Require(obj,"rig"))!=rig || !clips.emplace(clip.m_Name,motion.m_Clips.size()).second)
                    throw std::runtime_error("duplicate or incompatible clip " + clip.m_Name);
                std::set<std::pair<std::uint32_t,int>> used;
                for (const auto& curve : RequireType(Require(obj,"tracks"),ValueType::Array).GetArray())
                {
                    const auto& fields=RequireType(curve,ValueType::Object).GetObject();
                    auto& track=clip.m_Tracks.emplace_back();
                    track.m_Joint=static_cast<std::uint32_t>(jointIndex(Require(fields,"joint")));
                    const auto channel=ReadInt(Require(fields,"path"),0,2);
                    if (!used.emplace(track.m_Joint,channel).second) throw std::runtime_error("duplicate curve");
                    track.m_Path=static_cast<MeshAnimationPath>(channel);
                    track.m_Interpolation=RequireType(Require(fields,"step"),ValueType::Bool).GetBool() ?
                        MeshAnimationInterpolation::Step : MeshAnimationInterpolation::Linear;
                    for (const auto& key : RequireType(Require(fields,"keys"),ValueType::Array).GetArray())
                    {
                        const auto& row=RequireType(key,ValueType::Array).GetArray();
                        if (row.size()!=5) throw std::runtime_error("invalid motion key");
                        const auto time=ReadNumber(row[0],0,clip.m_Duration);
                        const auto number=[&](int i) {return ReadNumber(row[i],-1e6,1e6);};
                        const Ant::Math::Vector4 values(number(1),number(2),number(3),number(4));
                        if ((!track.m_Keys.empty() && track.m_Keys.back().m_Time>=time) ||
                            (channel==1 && std::abs(values.Length()-1)>.0001))
                            throw std::runtime_error("invalid key order or rotation in " + clip.m_Name);
                        track.m_Keys.push_back({time,values});
                    }
                    if (track.m_Keys.empty()) throw std::runtime_error("empty motion curve");
                }
                if (clip.m_Tracks.empty()) throw std::runtime_error("clip has no curves");
                auto& events=motion.m_Markers.emplace_back();
                for (const auto& event : RequireType(Require(obj,"events"),ValueType::Array).GetArray())
                {
                    const auto& fields=RequireType(event,ValueType::Object).GetObject();
                    const auto time=ReadNumber(Require(fields,"time"),0,clip.m_Duration);
                    if (time<=0 || (!events.empty() && time<events.back().m_Time))
                        throw std::runtime_error("markers must be ordered in (0,duration]");
                    events.push_back({time,ReadString(Require(fields,"name"))});
                }
                motion.m_Clips.push_back(std::move(clip));
            }
            if (motion.m_Clips.empty()) throw std::runtime_error("skin requires a motion clip");
            if (const auto layer=link.find("layer"); layer!=link.end())
            {
                const auto& fields=RequireType(layer->second,ValueType::Object).GetObject();
                motion.m_Layer=MotionLayer{clips.at(ReadString(Require(fields,"during"))),
                    clips.at(ReadString(Require(fields,"clip"))), jointIndex(Require(fields,"joint")),
                    ReadNumber(Require(fields,"weight"),0,1)};
            }
            if (const auto feet=link.find("plantFeet"); feet!=link.end())
            {
                for (const auto& name : RequireType(feet->second,ValueType::Array).GetArray())
                {
                    const auto i=jointIndex(name);
                    const auto parent=source.m_Rig[i].m_Parent;
                    if (motion.m_Feet.size()>=2 || parent<0 || source.m_Rig[parent].m_Parent<0)
                        throw std::runtime_error("expected a foot with knee and hip");
                    motion.m_Feet.push_back({i,0});
                }
            }
        }
        catch (const std::exception& e)
        {
            throw std::runtime_error(file + ": " + e.what());
        }
        return sources;
    }

    static GameplayConfiguration ParseGameplayDefinition(const Ant::Json::Value& document)
    {
        const auto& root = RequireType(document, ValueType::Object).GetObject();
        const int version = ReadInt(Require(root, "version"), 1, 2);
        GameplayConfiguration config;
        if (const auto mappings=root.find("actions"); mappings!=root.end())
        {
            std::set<std::tuple<InputContext,int,std::string>> occupied;
            for (const auto& item : RequireType(mappings->second,ValueType::Array).GetArray())
            {
                const auto& entry=RequireType(item,ValueType::Object).GetObject();
                ActionSource source;
                const auto context=ReadString(Require(entry,"context"));
                if (context=="menu") source.m_Context=InputContext::Menu;
                else if (context=="editor") source.m_Context=InputContext::EditorPlay;
                else if (context!="game") throw std::runtime_error("unknown action context "+context);
                source.m_Name=ReadString(Require(entry,"action"));
                source.m_Input=ReadString(Require(entry,"input"));
                source.m_Priority=ReadInt(Require(entry,"priority"),-1000,1000);
                source.m_bAxis=RequireType(Require(entry,"axis"),ValueType::Bool).GetBool();
                source.m_Scale=OptionalNumber(entry,"scale",1,-1000,1000);
                if (source.m_Input.size()==1 && source.m_Input[0]>='a' && source.m_Input[0]<='z')
                    source.m_Input[0]=static_cast<char>(source.m_Input[0]-'a'+'A');
                if (!occupied.emplace(source.m_Context,source.m_Priority,source.m_Input).second)
                    throw std::runtime_error("duplicate action with identical priority "+source.m_Name);
                config.m_Actions.push_back(std::move(source));
            }
            ProjectActions{}.SetSources(config.m_Actions);
        }
        if (const auto menu=root.find("menu"); menu!=root.end())
        {
            const auto& menuDoc=RequireType(menu->second,ValueType::Object).GetObject();
            config.m_Menu.m_Title=ReadString(Require(menuDoc,"title"));
            config.m_Menu.m_Description=ReadString(Require(menuDoc,"description"));
            for (const auto& page : RequireType(Require(menuDoc,"sections"),ValueType::Array).GetArray())
            {
                const auto& fields=RequireType(page,ValueType::Object).GetObject();
                auto& section=config.m_Menu.m_Sections.emplace_back();
                section.m_Title=ReadString(Require(fields,"label"));
                for (const auto& item : RequireType(Require(fields,"items"),ValueType::Array).GetArray())
                {
                    const auto& row=RequireType(item,ValueType::Object).GetObject();
                    auto& setting=section.m_Items.emplace_back();
                    setting.m_Label=ReadString(Require(row,"label"));
                    setting.m_Action=ReadString(Require(row,"action"));
                    const auto& action=setting.m_Action;
                    if (!RebindableAction(action) && action!="volume" && action!="ambient" &&
                        action!="effects" && action!="interface" && action!="continue" && action!="reset")
                        throw std::runtime_error("unknown interface control "+action);
                }
                if (section.m_Items.empty() || section.m_Items.size()>10)
                    throw std::runtime_error("menu page requires 1 to 10 controls");
            }
            if (config.m_Menu.m_Sections.empty() || config.m_Menu.m_Sections.size()>5)
                throw std::runtime_error("menu requires 1 to 5 sections");
        }
        if (const auto bindings=root.find("skins"); bindings!=root.end())
            for (const auto& name : RequireType(bindings->second,ValueType::Array).GetArray())
                config.m_Skins.push_back(ReadString(name));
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
            if (object.contains("speed") && object.contains("walkSpeed"))
                throw std::runtime_error("gameplay scene must specify only one of speed and walkSpeed");
            settings.m_WalkSpeed = OptionalNumber(object, object.contains("speed") ? "speed" : "walkSpeed",
                                                   settings.m_WalkSpeed, 0.1, 30);
            settings.m_SprintSpeed = OptionalNumber(object, "sprintSpeed", settings.m_WalkSpeed, settings.m_WalkSpeed, 50);
            settings.m_JumpSpeed = OptionalNumber(object, "jumpSpeed", 0, 0, 20);
            settings.m_ArmLength = OptionalNumber(object, "cameraDistance", 0, 0, 25);
            settings.m_Shoulder = OptionalNumber(object, "cameraShoulder", 0, -2, 2);
            settings.m_TurnRate = OptionalNumber(object, "turnToMovement", 0, 0, 3600);
            settings.m_Acceleration = OptionalNumber(object, "acceleration", 0, 0, 500);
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
            const Value empty = Value::FromArray({});
            const auto bindings = [&](const char* key) -> const Value& {
                const auto it = object.find(key);
                if (version == 2 && it == object.end()) return empty;
                const auto& list = RequireType(Require(object, key), ValueType::Array);
                if (version == 2 && !list.GetArray().empty())
                    throw std::runtime_error(std::string("gameplay v2 stores ") + key + " on scene components");
                return list;
            };
            const auto& colliders = bindings("colliders");
            const auto& components = bindings("components");
            if (!colliders.GetArray().empty() || !components.GetArray().empty())
                scene.m_SourceDigest = ComputeContentSha256(Ant::Json::Write(Value::FromObject(
                    {{"colliders", colliders}, {"components", components}}), false));
            for (const auto& collider : colliders.GetArray())
            {
                const auto& fields = RequireType(collider, ValueType::Object).GetObject();
                scene.m_Colliders.push_back(
                    {ReadActor(Require(fields, "actor")), ReadKind(Require(fields, "kind")),
                     ReadVector(Require(fields, "center"), -1e6, 1e6),
                     ReadVector(Require(fields, "halfExtents"), 0.001, 1e6)});
            }
            for (const auto& component : components.GetArray())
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
        const auto version=ReadInt(Require(root, "version"), 1, 2);
        GameplayUserSettings settings{ReadNumber(Require(root, "volume"), 0, 1)};
        if (version==2)
        {
            const auto& levels=RequireType(Require(root,"gains"),ValueType::Array).GetArray();
            if (levels.size()!=settings.m_Controls.m_Gains.size())
                throw std::runtime_error("invalid audio bus count");
            for (std::size_t i=0; i<levels.size(); ++i) settings.m_Controls.m_Gains[i]=ReadNumber(levels[i],0,1);
            for (const auto& [name,key] : RequireType(Require(root,"keys"),ValueType::Object).GetObject())
            {
                if (!RebindableAction(name) || !GameplayInputBindings::ValidDeviceInput(ReadString(key)))
                    throw std::runtime_error("unknown saved binding "+name);
                settings.m_Controls.m_Keys.emplace(name,key.GetString());
            }
        }
        return settings;
    }

    void WriteGameplayUserSettings(const std::filesystem::path& path, const GameplayUserSettings& settings)
    {
        Value::Object keys;
        for (const auto& [name,key] : settings.m_Controls.m_Keys)
            keys.emplace(name,Value::FromString(key));
        Value::Array gains;
        for (const auto level:settings.m_Controls.m_Gains) gains.push_back(Value::FromDouble(level));
        WriteDocument(path, Value::FromObject({
            {"version", Value::FromInt64(2)}, {"volume", Value::FromDouble(settings.m_Volume)},
            {"gains",Value::FromArray(std::move(gains))},{"keys",Value::FromObject(std::move(keys))}
        }));
    }

    GameplaySave ReadGameplaySave(const std::filesystem::path& path, const SceneDefinitions& scenes,
        std::span<const std::string> regions)
    {
        const auto document = ReadDocument(path, MaxSaveBytes);
        const auto& root = RequireType(document, ValueType::Object).GetObject();
        const int version = ReadInt(Require(root, "version"), 1, 6);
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
        const auto validKey = [](std::string_view key) {
            if (key.empty() || key.size() > 256 || key.find('\0') != std::string_view::npos)
                throw std::runtime_error("invalid checkpoint state key");
        };
        if (flags.size() > MaxGameplayStateEntries)
            throw std::runtime_error("checkpoint exceeds its state entry limit");
        for (const auto& [key, value] : flags)
        {
            validKey(key);
            save.m_Flags.emplace(key, RequireType(value, ValueType::Bool).GetBool());
        }
        if (version < 3)
            return save;

        if (version >= 6)
        {
            const auto& motions=RequireType(Require(root,"motions"),ValueType::Array).GetArray();
            if (motions.size()>MaxGameplayStateEntries) throw std::runtime_error("too many saved motions");
            for (const auto& motion : motions)
            {
                const auto& entry=RequireType(motion,ValueType::Object).GetObject();
                const auto id=ReadActor(Require(entry,"component"));
                Ant::Scene::StaticMeshComponent::PlaybackState state;
                state.m_Source=ReadString(Require(entry,"source"));
                state.m_Target=ReadString(Require(entry,"target"));
                state.m_TimeA=ReadNumber(Require(entry,"timeA"),0,86400);
                state.m_TimeB=ReadNumber(Require(entry,"timeB"),0,86400);
                state.m_Blend=ReadNumber(Require(entry,"blend"),0,1);
                state.m_Duration=ReadNumber(Require(entry,"duration"),0,86400);
                state.m_Elapsed=ReadNumber(Require(entry,"elapsed"),0,state.m_Duration);
                state.m_Rate=ReadNumber(Require(entry,"rate"),.01,8);
                state.m_bHeld=RequireType(Require(entry,"held"),ValueType::Bool).GetBool();
                if (!save.m_Motions.emplace(id,std::move(state)).second)
                    throw std::runtime_error("duplicate saved motion " + id.ToString());
            }
        }
        if (version >= 5)
        {
            save.m_Velocity = ReadVector(Require(root, "velocity"), -500, 500);
            const auto& bodies = RequireType(Require(root, "bodies"), ValueType::Array).GetArray();
            if (bodies.size() > MaxGameplayStateEntries)
                throw std::runtime_error("too many saved rigid bodies");
            for (const auto& record : bodies)
            {
                const auto& fields = RequireType(record, ValueType::Object).GetObject();
                const auto id = ReadActor(Require(fields, "id"));
                SavedBody body;
                body.m_Phase = ReadNumber(Require(fields, "phase"), 0, 1);
                body.m_bKinematic = RequireType(Require(fields, "kinematic"), ValueType::Bool).GetBool();
                auto& state = body.m_State;
                state.m_Pose.m_Position = ReadVector(Require(fields, "position"), -1e9, 1e9);
                state.m_LinearVelocity = ReadVector(Require(fields, "linear"), -1000, 1000);
                state.m_AngularVelocity = ReadVector(Require(fields, "angular"), -1000, 1000);
                state.m_bSleeping = RequireType(Require(fields, "sleeping"), ValueType::Bool).GetBool();
                const auto& q = RequireType(Require(fields, "rotation"), ValueType::Array).GetArray();
                if (q.size() != 4) throw std::runtime_error("rigid body rotation requires four coordinates");
                state.m_Pose.m_Rotation = Ant::Math::Quaternion(
                    ReadNumber(q[0], -1, 1), ReadNumber(q[1], -1, 1),
                    ReadNumber(q[2], -1, 1), ReadNumber(q[3], -1, 1));
                if (!state.m_Pose.m_Rotation.IsNormalized(1e-5) || !save.m_Bodies.emplace(id, body).second)
                    throw std::runtime_error("invalid rotation or duplicate physics identity " + id.ToString());
            }
        }
        if (version >= 4)
        {
            const auto& active = RequireType(Require(root, "regions"), ValueType::Array).GetArray();
            if (active.size() > regions.size()) throw std::runtime_error("invalid checkpoint region count");
            std::set<std::string> unique;
            for (const auto& item : active)
            {
                auto id = ReadScene(item);
                if (std::ranges::find(regions, id) == regions.end() || !unique.insert(id).second)
                    throw std::runtime_error("checkpoint contains an unknown or duplicate region " + id);
                save.m_Regions.push_back(std::move(id));
            }
        }

        const auto& numbers = RequireType(Require(root, "numbers"), ValueType::Object).GetObject();
        const auto& references = RequireType(Require(root, "references"), ValueType::Object).GetObject();
        if (flags.size() + numbers.size() + references.size() > MaxGameplayStateEntries)
            throw std::runtime_error("checkpoint exceeds its state entry limit");
        for (const auto& [key, value] : numbers)
        {
            validKey(key);
            if (flags.contains(key))
                throw std::runtime_error("duplicate checkpoint state key " + key);
            const auto& fields = RequireType(value, ValueType::Object).GetObject();
            const auto type = ReadString(Require(fields, "type"));
            const auto& encoded = Require(fields, "value");
            if (type == "int32")
                save.m_Numbers.emplace(key, ReadInt(encoded, INT32_MIN, INT32_MAX));
            else if (type == "double")
            {
                constexpr auto maxDouble = std::numeric_limits<double>::max();
                save.m_Numbers.emplace(key, ReadNumber(encoded, -maxDouble, maxDouble));
            }
            else
                throw std::runtime_error("unknown checkpoint number type " + type);
        }
        for (const auto& [key, value] : references)
        {
            validKey(key);
            if (flags.contains(key) || numbers.contains(key))
                throw std::runtime_error("duplicate checkpoint state key " + key);
            const auto& fields = RequireType(value, ValueType::Object).GetObject();
            auto targetScene = ReadScene(Require(fields, "scene"));
            if (!scenes.contains(targetScene) && std::ranges::find(regions, targetScene) == regions.end())
                throw std::runtime_error("checkpoint reference points to an unknown scene " + targetScene);
            save.m_References.emplace(key, SavedObjectReference{std::move(targetScene),
                ReadActor(Require(fields, "object"))});
        }
        const auto& instances = RequireType(Require(root, "instances"), ValueType::Array).GetArray();
        if (instances.size() > MaxSavedPrefabInstances)
            throw std::runtime_error("checkpoint exceeds its prefab instance limit");
        std::map<std::string, std::set<Ant::Scene::SceneObjectId>, std::less<>> objectIds;
        for (const auto& entry : instances)
        {
            const auto& fields = RequireType(entry, ValueType::Object).GetObject();
            SavedPrefabInstance instance;
            instance.m_Scene = ReadScene(Require(fields, "scene"));
            if (!scenes.contains(instance.m_Scene))
                throw std::runtime_error("checkpoint prefab belongs to an unknown scene " + instance.m_Scene);
            const auto prefab = Ant::Asset::AssetId::Parse(ReadString(Require(fields, "prefab")));
            if (!prefab || !prefab.GetValue().IsPersistent())
                throw std::runtime_error("checkpoint prefab needs a persistent asset ID");
            instance.m_Prefab = prefab.GetValue();
            const auto& revision = Require(fields, "revision");
            if (revision.GetType() == ValueType::UnsignedInteger)
                instance.m_PrefabRevision = revision.GetUnsignedInteger();
            else if (revision.GetType() == ValueType::Integer && revision.GetInteger() > 0)
                instance.m_PrefabRevision = static_cast<std::uint64_t>(revision.GetInteger());
            if (instance.m_PrefabRevision == 0)
                throw std::runtime_error("checkpoint prefab revision must be positive");
            instance.m_Actor = ReadActor(Require(fields, "actor"));
            instance.m_Position = ReadVector(Require(fields, "position"), -MaxSavedPosition, MaxSavedPosition);
            const auto& mapping = RequireType(Require(fields, "mapping"), ValueType::Object).GetObject();
            if (mapping.empty() || mapping.size() > MaxSavedPrefabObjects)
                throw std::runtime_error("checkpoint prefab has an invalid object mapping size");
            bool hasActor = false;
            auto& ids = objectIds[instance.m_Scene];
            for (const auto& [source, target] : mapping)
            {
                Ant::Scene::SceneObjectId templateId;
                const auto objectId = ReadActor(target);
                if (!Ant::Scene::SceneObjectId::TryParse(source, templateId) ||
                    !instance.m_Mapping.emplace(templateId, objectId).second)
                    throw std::runtime_error("invalid checkpoint prefab template object ID " + source);
                if (!ids.insert(objectId).second)
                    throw std::runtime_error("duplicate checkpoint prefab object ID " + objectId.ToString() +
                        " in scene " + instance.m_Scene);
                hasActor |= objectId == instance.m_Actor;
            }
            if (!hasActor)
                throw std::runtime_error("checkpoint prefab mapping does not include instance actor " +
                    instance.m_Actor.ToString());
            save.m_Instances.push_back(std::move(instance));
        }
        return save;
    }

    void WriteGameplaySave(const std::filesystem::path& path, const GameplaySave& save)
    {
        Value::Object flags;
        for (const auto& [key, value] : save.m_Flags)
            flags.emplace(key, Value::FromBool(value));
        Value::Object numbers;
        for (const auto& [key, value] : save.m_Numbers)
        {
            const auto* integer = std::get_if<std::int32_t>(&value);
            numbers.emplace(key, Value::FromObject({
                {"type", Value::FromString(integer ? "int32" : "double")},
                {"value", integer ? Value::FromInt64(*integer) : Value::FromDouble(std::get<double>(value))},
            }));
        }
        Value::Object references;
        for (const auto& [key, value] : save.m_References)
            references.emplace(key, Value::FromObject({
                {"scene", Value::FromString(value.m_Scene)},
                {"object", Value::FromString(value.m_Object.ToString())},
            }));
        Value::Array instances;
        for (const auto& instance : save.m_Instances)
        {
            Value::Object mapping;
            for (const auto& [source, target] : instance.m_Mapping)
                mapping.emplace(source.ToString(), Value::FromString(target.ToString()));
            const auto position = instance.m_Position;
            instances.push_back(Value::FromObject({
                {"scene", Value::FromString(instance.m_Scene)},
                {"prefab", Value::FromString(instance.m_Prefab.ToString())},
                {"revision", Value::FromUInt64(instance.m_PrefabRevision)},
                {"actor", Value::FromString(instance.m_Actor.ToString())},
                {"position", Value::FromArray({Value::FromDouble(position.X()), Value::FromDouble(position.Y()),
                    Value::FromDouble(position.Z())})},
                {"mapping", Value::FromObject(std::move(mapping))},
            }));
        }
        const auto p = save.m_Position;
        const bool physics = !save.m_Motions.empty() || !save.m_Bodies.empty() || save.m_Velocity.LengthSquared() > 0;
        Value::Object fields{
                {"version", Value::FromInt64(!save.m_Motions.empty() ? 6 : physics ? 5 : save.m_Regions.empty() ? 3 : 4)},
                {"scene", Value::FromString(save.m_Scene)},
                {"player", Value::FromString(save.m_Player.ToString())},
                {"position", Value::FromArray({Value::FromDouble(p.X()), Value::FromDouble(p.Y()),
                                               Value::FromDouble(p.Z())})},
                {"yaw", Value::FromDouble(save.m_Yaw)},
                {"pitch", Value::FromDouble(save.m_Pitch)},
                {"state", Value::FromObject(std::move(flags))},
                {"numbers", Value::FromObject(std::move(numbers))},
                {"references", Value::FromObject(std::move(references))},
                {"instances", Value::FromArray(std::move(instances))},
        };
        if (!save.m_Motions.empty())
        {
            if (save.m_Motions.size()>MaxGameplayStateEntries) throw std::runtime_error("too many saved motions");
            Value::Array motions;
            for (const auto& [id, state] : save.m_Motions)
                motions.push_back(Value::FromObject({
                    {"component",Value::FromString(id.ToString())},
                    {"source",Value::FromString(state.m_Source)}, {"target",Value::FromString(state.m_Target)},
                    {"timeA",Value::FromDouble(state.m_TimeA)}, {"timeB",Value::FromDouble(state.m_TimeB)},
                    {"blend",Value::FromDouble(state.m_Blend)}, {"duration",Value::FromDouble(state.m_Duration)},
                    {"elapsed",Value::FromDouble(state.m_Elapsed)}, {"rate",Value::FromDouble(state.m_Rate)},
                    {"held",Value::FromBool(state.m_bHeld)}
                }));
            fields.emplace("motions",Value::FromArray(std::move(motions)));
        }
        if (physics)
        {
            if (save.m_Bodies.size() > MaxGameplayStateEntries)
                throw std::runtime_error("too many saved rigid bodies");
            const auto vector = [](Vector3 v) {
                return Value::FromArray({Value::FromDouble(v.X()), Value::FromDouble(v.Y()), Value::FromDouble(v.Z())});
            };
            Value::Array bodies;
            for (const auto& [id, body] : save.m_Bodies)
            {
                const auto& state = body.m_State;
                const auto& q = state.m_Pose.m_Rotation;
                bodies.push_back(Value::FromObject({
                    {"id", Value::FromString(id.ToString())},
                    {"phase", Value::FromDouble(body.m_Phase)},
                    {"kinematic", Value::FromBool(body.m_bKinematic)},
                    {"position", vector(state.m_Pose.m_Position)},
                    {"rotation", Value::FromArray({Value::FromDouble(q.X()), Value::FromDouble(q.Y()),
                                                    Value::FromDouble(q.Z()), Value::FromDouble(q.W())})},
                    {"linear", vector(state.m_LinearVelocity)}, {"angular", vector(state.m_AngularVelocity)},
                    {"sleeping", Value::FromBool(state.m_bSleeping)},
                }));
            }
            fields.emplace("velocity", vector(save.m_Velocity));
            fields.emplace("bodies", Value::FromArray(std::move(bodies)));
        }
        if (physics || !save.m_Regions.empty())
        {
            Value::Array regions;
            for (const auto& id : save.m_Regions) regions.push_back(Value::FromString(id));
            fields.emplace("regions", Value::FromArray(std::move(regions)));
        }
        WriteDocument(path, Value::FromObject(std::move(fields)), MaxSaveBytes);
    }

    std::vector<GameplayActions> ReadGameplayRecording(const std::filesystem::path& path)
    {
        const auto document = ReadDocument(path, 32 * 1024 * 1024);
        const auto& root = RequireType(document, ValueType::Object).GetObject();
        const bool extended = ReadInt(Require(root, "version"), 1, 2) == 2;
        (void)ReadInt(Require(root, "simulationHz"), GameplayClock::SimulationsPerSecond,
                      GameplayClock::SimulationsPerSecond);
        std::vector<GameplayActions> result;
        for (const auto& frame : RequireType(Require(root, "frames"), ValueType::Array).GetArray())
        {
            const auto& values = RequireType(frame, ValueType::Array).GetArray();
            if (values.size() != (extended ? 7u : 5u))
                throw std::runtime_error("unexpected gameplay action frame width");
            result.push_back({ReadInt(values[0], -1, 1), ReadInt(values[1], -1, 1),
                              ReadInt(values[2], -32768, 32767), ReadInt(values[3], -32768, 32767),
                              RequireType(values[4], ValueType::Bool).GetBool(),
                              extended && RequireType(values[5], ValueType::Bool).GetBool(),
                              extended && RequireType(values[6], ValueType::Bool).GetBool()});
        }
        if (result.empty())
            throw std::runtime_error("gameplay recording has no fixed steps");
        return result;
    }

    void WriteGameplayRecording(const std::filesystem::path& path,
                                const std::vector<GameplayActions>& frames)
    {
        const bool extended = std::ranges::any_of(frames, [](const auto& frame) {
            return frame.m_bJump || frame.m_bSprint;
        });
        Value::Array recorded;
        recorded.reserve(frames.size());
        for (const auto& frame : frames)
        {
            Value::Array values{Value::FromInt64(frame.m_MoveForward), Value::FromInt64(frame.m_MoveRight),
                Value::FromInt64(frame.m_LookX), Value::FromInt64(frame.m_LookY), Value::FromBool(frame.m_bInteract)};
            if (extended)
            {
                values.push_back(Value::FromBool(frame.m_bJump));
                values.push_back(Value::FromBool(frame.m_bSprint));
            }
            recorded.push_back(Value::FromArray(std::move(values)));
        }
        WriteDocument(path,
                      Value::FromObject({
                          {"version", Value::FromInt64(extended ? 2 : 1)},
                          {"simulationHz", Value::FromInt64(GameplayClock::SimulationsPerSecond)},
                          {"frames", Value::FromArray(std::move(recorded))},
                      }));
    }
} // namespace Ant::Game::Private

namespace Ant::Game
{
    bool LegacyGameplayBindings::UseSidecar(std::string_view importedDigest, std::string_view sceneId) const
    {
        if (m_SourceDigest.empty()) return false;
        if (importedDigest.empty()) return true;
        if (importedDigest != m_SourceDigest)
            throw std::runtime_error("Game/gameplay.json bindings changed after migration for scene " +
                std::string(sceneId) + "; reconcile the scene components and clear the archived colliders/components lists");
        return false;
    }

    LegacyGameplayBindingIndex ReadLegacyGameplayBindingIndex(std::string_view configBytes)
    {
        auto config = Private::ReadVerifiedGameplayConfig(configBytes);
        LegacyGameplayBindingIndex result;
        for (auto& [id, scene] : config.m_Scenes)
            result.emplace(id, std::move(static_cast<LegacyGameplayBindings&>(scene)));
        return result;
    }

    std::optional<LegacyGameplayBindings> ReadLegacyGameplayBindings(
        const std::filesystem::path& path, std::string_view sceneId)
    {
        if (!std::filesystem::exists(path)) return std::nullopt;
        auto config = Private::ReadGameplayConfig(path);
        const auto found = config.m_Scenes.find(sceneId);
        if (found == config.m_Scenes.end()) return std::nullopt;
        return std::move(static_cast<LegacyGameplayBindings&>(found->second));
    }

    GameplayControls ReadGameplayControls(std::string_view source)
    {
        const auto data=Private::ReadVerifiedGameplayConfig(source);
        GameplayControls result;
        result.m_SaveSlot=data.m_SaveSlot;
        result.m_Levels.reserve(data.m_Scenes.size());
        for(const auto& [id,scene]:data.m_Scenes)
        {
            const auto& settings=scene.m_Settings;
            result.m_Levels.push_back({id,scene.m_Player,scene.m_Camera,settings.m_WalkSpeed,
                settings.m_SprintSpeed,settings.m_JumpSpeed,settings.m_ArmLength,settings.m_Shoulder});
        }
        return result;
    }

    void ValidateGameplayConfiguration(const std::filesystem::path& packageRoot)
    {
        const auto config=ResolveRuntimeFile(packageRoot, GameplayConfigPath);
        const auto definition=Private::ReadGameplayConfig(config);
        (void)Private::ReadMotionSources(config.parent_path(),definition.m_Skins);
    }

    GameplayModuleFiles ReadGameplayModuleFiles(const std::filesystem::path& packageRoot,
                                               const std::filesystem::path& authoringConfig)
    {
        const auto config = Private::ReadDocument(
            authoringConfig.empty() ? ResolveRuntimeFile(packageRoot, GameplayConfigPath) : authoringConfig,
            8 * 1024 * 1024);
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
