#include "EditorContext.h"

#include "IO/AtomicFileWriter.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace Ant::Editor
{
    namespace
    {
        using namespace Ant::Math;
        using Json::Value;
        using Json::ValueType;
        using Camera=EditorSceneViewState::Camera;
        namespace fs=std::filesystem;

        fs::path SettingsPath(const EditorContext& context)
        {
            return context.GetProjectContext().GetProjectRoot()/"Saved/Editor/Views"/
                   (context.GetDocument().GetSceneId().ToString()+".json");
        }

        const Value::Object& Object(const Value& value)
        {
            if(value.GetType()!=ValueType::Object) throw std::runtime_error("Invalid view record");
            return value.GetObject();
        }

        const Value::Array& Array(const Value& value,std::size_t n)
        {
            if(value.GetType()!=ValueType::Array || value.GetArray().size()!=n)
                throw std::runtime_error("Invalid camera components");
            return value.GetArray();
        }

        double Number(const Value& value)
        {
            double result=0;
            switch(value.GetType())
            {
            case ValueType::Integer: result=double(value.GetInteger());break;
            case ValueType::UnsignedInteger: result=double(value.GetUnsignedInteger());break;
            case ValueType::Number: result=value.GetNumber();break;
            default: throw std::runtime_error("Invalid view number");
            }
            if(!std::isfinite(result)) throw std::runtime_error("Non-finite view number");
            return result;
        }

        Value Coordinates(std::initializer_list<double> values)
        {
            Value::Array items;
            for(auto n:values) items.push_back(Value::FromDouble(n));
            return Value::FromArray(std::move(items));
        }

        Value EncodePose(const Transform& t)
        {
            const auto p=t.GetLocation(), s=t.GetScale();
            const auto q=t.GetRotation();
            return Coordinates({p.X(),p.Y(),p.Z(),q.X(),q.Y(),q.Z(),q.W(),s.X(),s.Y(),s.Z()});
        }
        Transform DecodePose(const Value& value)
        {
            const auto& t=Array(value,10);
            Transform result({Number(t[0]),Number(t[1]),Number(t[2])},
                {Number(t[3]),Number(t[4]),Number(t[5]),Number(t[6])},
                {Number(t[7]),Number(t[8]),Number(t[9])});
            const auto scale=result.GetScale();
            if(!result.IsValid() || std::abs(scale.X()*scale.Y()*scale.Z())<1.e-12)
                throw std::runtime_error("Invalid camera transform");
            return result;
        }
        Value Encode(const Camera& c)
        {
            return Value::FromObject({
                {"Pose",EncodePose(c.m_Pose)}, {"Perspective",EncodePose(c.m_Perspective)},
                {"Pivot",Coordinates({c.m_Pivot.X(),c.m_Pivot.Y(),c.m_Pivot.Z()})},
                {"Lens",Coordinates({c.m_Fov,c.m_Near,c.m_Far})},
                {"Orbit",Value::FromDouble(c.m_OrbitDistance)},
                {"Height",Value::FromDouble(c.m_OrthoHeight)},
                {"Projection",Value::FromInt64(c.m_Projection)}});
        }
        Camera Decode(const Value& value)
        {
            const auto& item=Object(value);
            const auto& p=Array(item.at("Pivot"),3);
            const auto& lens=Array(item.at("Lens"),3);
            const auto mode=item.at("Projection").ReadInt();
            if(!mode || mode.GetValue()<0 || mode.GetValue()>6) throw std::runtime_error("Invalid projection");
            Camera c{DecodePose(item.at("Pose")),DecodePose(item.at("Perspective")),
                {Number(p[0]),Number(p[1]),Number(p[2])},Number(item.at("Orbit")),Number(item.at("Height")),
                Number(lens[0]),Number(lens[1]),Number(lens[2]),mode.GetValue()};
            if(c.m_Fov<=0 || c.m_Fov>=180 || c.m_Near<=0 || c.m_Far<=c.m_Near ||
               c.m_OrbitDistance<=0 || c.m_OrthoHeight<=0)
                throw std::runtime_error("Invalid view limits");
            return c;
        }

        std::string Serialize(const EditorSceneViewState& state)
        {
            Value::Array slots;
            for(std::size_t n=0;n<state.m_Bookmarks.size();++n)
            {
                if(!state.m_Bookmarks[n]) slots.push_back(Value::Null());
                else
                {
                    if (state.m_ViewNames[n].size()>128) throw std::runtime_error("Name too long");
                    auto camera=Encode(*state.m_Bookmarks[n]);
                    (void)Decode(camera);
                    slots.push_back(Value::FromObject({{"Name",Value::FromString(state.m_ViewNames[n])},
                                                       {"View",std::move(camera)}}));
                }
            }
            auto opening=state.m_OpeningView ? Encode(*state.m_OpeningView) : Value::Null();
            if(!opening.IsNull()) (void)Decode(opening);
            return Json::Write(Value::FromObject({
                {"Version",Value::FromInt64(1)},{"Slots",Value::FromArray(std::move(slots))},
                {"OpeningView",std::move(opening)}}),true);
        }
    }

    void EditorContext::LoadViewSettings()
    {
        if(!m_Document.IsOpen() || m_Document.GetPath().empty()) return;
        auto& state=SceneView();
        if(state.m_ViewsLoaded) return;
        state.m_ViewsLoaded=true;
        try
        {
            const auto path=SettingsPath(*this);
            if(!fs::exists(path)) return;
            if(fs::file_size(path)>128*1024) throw std::runtime_error("View file too large");
            std::ifstream stream(path,std::ios::binary);
            const std::string data{std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()};
            const auto parsed=Json::Parse(data,"viewport settings");
            if(!parsed) throw std::runtime_error("Invalid view settings");
            const auto& root=Object(parsed.GetValue());
            const auto version=root.at("Version").ReadInt();
            if(!version || version.GetValue()!=1) throw std::runtime_error("Unknown view settings version");
            const auto& slots=Array(root.at("Slots"),9);
            EditorSceneViewState loaded;
            for(std::size_t n=0;n<slots.size();++n)
            {
                if(slots[n].IsNull()) continue;
                const auto& entry=Object(slots[n]);
                const auto& label=entry.at("Name");
                if(label.GetType()!=ValueType::String || label.GetString().size()>128)
                    throw std::runtime_error("Invalid camera name");
                loaded.m_ViewNames[n]=label.GetString();
                loaded.m_Bookmarks[n]=Decode(entry.at("View"));
            }
            const auto& opening=root.at("OpeningView");
            if(!opening.IsNull()) loaded.m_OpeningView=Decode(opening);
            state.m_Bookmarks=std::move(loaded.m_Bookmarks);
            state.m_ViewNames=std::move(loaded.m_ViewNames);
            state.m_OpeningView=loaded.m_OpeningView;
            state.m_ViewFingerprint=IO::AtomicFileWriter::ComputeFingerprint(data).ToHexString();
        }
        catch(const std::exception&)
        {
            state.m_ViewIssue="Could not read the view file. Bookmarks are session only. Existing file retained.";
        }
    }

    Ant::Status EditorContext::SaveViewSettings()
    {
        if(!m_Document.IsOpen() || m_Document.GetPath().empty())
            return Ant::Status::Failure("Save the level before storing persistent camera views");
        auto& state=SceneView();
        if(!state.m_ViewsLoaded) return Ant::Status::Failure("Load camera views before saving");
        if(!state.m_ViewIssue.empty()) return Ant::Status::Failure(state.m_ViewIssue);
        try
        {
            using namespace IO;
            const auto path=SettingsPath(*this);
            const auto data=Serialize(state);
            fs::create_directories(path.parent_path());
            auto write=AtomicFileWriter::Prepare({.m_TargetPath=path,.m_Content=data,
                .m_Operation=state.m_ViewFingerprint.empty()?AtomicFileOperation::InstallIfAbsent:
                                                           AtomicFileOperation::ReplaceExisting});
            if(!write) return Ant::Status::Failure("Cannot save view settings: "+write.GetError().m_Reason);
            if(!state.m_ViewFingerprint.empty() &&
               write.GetValue().GetEvidence().m_Baseline.m_Content.ToHexString()!=state.m_ViewFingerprint)
                return Ant::Status::Failure("The saved views changed outside this editor. Reopen the project first.");
            const auto saved=AtomicFileWriter::Commit(std::move(write.GetValue()));
            if(!saved.m_Result.IsCommitted()) return Ant::Status::Failure(saved.m_Result.m_Reason);
            state.m_ViewFingerprint=AtomicFileWriter::ComputeFingerprint(data).ToHexString();
            return Ant::Status::Success();
        }
        catch(const std::exception& error)
        {
            return Ant::Status::Failure(std::string("Cannot save camera views: ")+error.what());
        }
    }
}
