#include "LevelSequence.h"

#include "Serialization/Json.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace Ant::Render
{
    namespace
    {
        using Json::Value;
        using Json::ValueType;
        using Blend=SequenceInterpolation;

        void Check(bool valid,std::string_view problem)
        {
            if(!valid) throw std::runtime_error(std::string("Level sequence: ")+std::string(problem));
        }

        const Value& Field(const Value& item,const char* name,ValueType type)
        {
            Check(item.GetType()==ValueType::Object,"expected an object");
            const auto it=item.GetObject().find(name);
            Check(it!=item.GetObject().end() && it->second.GetType()==type,std::string("missing or invalid ")+name);
            return it->second;
        }

        int Integer(const Value& item,const char* name)
        {
            Check(item.GetType()==ValueType::Object && item.GetObject().contains(name),"missing integer field");
            const auto n=item.GetObject().at(name).ReadInt();
            Check(n && n.GetValue()>=0 && n.GetValue()<=1000000,"invalid integer field");
            return static_cast<int>(n.GetValue());
        }

        double Number(const Value& value)
        {
            if(value.GetType()==ValueType::Number) return value.GetNumber();
            if(value.GetType()==ValueType::UnsignedInteger) return double(value.GetUnsignedInteger());
            if(value.GetType()==ValueType::Integer) return double(value.GetInteger());
            throw std::runtime_error("Level sequence: expected a number");
        }

        void Validate(const LevelSequence& clip)
        {
            Check(!clip.m_Scene.IsZero(),"save the level first");
            Check(clip.m_Rate>=1 && clip.m_Rate<=120,"frame rate must be between 1 and 120");
            Check(clip.m_LastFrame>=1 && clip.m_LastFrame<=216000,"end frame must be between 1 and 216000");
            Check(clip.m_Tracks.size()<=2048 && clip.m_Markers.size()<=4096,"too many tracks or markers");
            const auto named=[](std::string_view s) {
                return !s.empty() && s.size()<=512 && std::ranges::none_of(s,[](unsigned char c){return c<32;});
            };
            int prior=-1;
            for(const auto& marker:clip.m_Markers)
            {
                Check(named(marker.m_Name) && marker.m_Frame>prior && marker.m_Frame<=clip.m_LastFrame,
                      "invalid or duplicate marker");
                prior=marker.m_Frame;
            }
            std::set<Scene::SceneObjectId> bound;
            std::size_t total=0;
            for(const auto& row:clip.m_Tracks)
            {
                Check(named(row.m_Name) && bound.insert(row.m_Actor).second,"invalid or duplicate track");
                prior=-1;
                total+=row.m_Keys.size();
                Check(total<=50000,"too many keys");
                for(const auto& k:row.m_Keys)
                {
                    Check(k.m_Frame>prior && k.m_Frame<=clip.m_LastFrame,"keys must be distinct, ordered and inside the range");
                    prior=k.m_Frame;
                    Check(k.m_Blend==Blend::Smooth || k.m_Blend==Blend::Linear || k.m_Blend==Blend::Hold,"invalid interpolation");
                    Check(k.m_Pose.IsValid() && !k.m_Pose.ToMatrix().ContainsNaN(),"invalid transform or rotation");
                    const auto p=k.m_Pose.GetLocation(),s=k.m_Pose.GetScale();
                    for(const auto v:{p.X(),p.Y(),p.Z(),s.X(),s.Y(),s.Z()})
                        Check(std::isfinite(v) && std::abs(v)<=1.e12,"transform is out of range");
                    if(row.IsCamera())
                    {
                        Check(s.Equals({1,1,1},1.e-6),"camera scale must be one");
                        Check(k.m_Fov>=1 && k.m_Fov<=175 && k.m_Near>=.0001 && k.m_Far<=1.e9 &&
                              k.m_Near<k.m_Far,"invalid camera lens");
                    }
                }
            }
        }

        Value Array(std::initializer_list<double> numbers)
        {
            Value::Array a;
            for(auto n:numbers) a.push_back(Value::FromDouble(n));
            return Value::FromArray(std::move(a));
        }

        const char* Name(Blend mode)
        {
            return mode==Blend::Hold?"Hold":mode==Blend::Linear?"Linear":"Smooth";
        }
    }

    std::string SequenceFile(Guid scene,bool packaged)
    {
        return std::string(packaged?"Game/Sequences/":"Config/Sequences/")+scene.ToString()+".json";
    }

    RenderCamera SequenceCamera(const SequenceKey& k,float width,float height)
    {
        RenderCamera view;
        view.m_WorldTransform=k.m_Pose;
        view.m_ViewportWidth=std::max(1.f,width);
        view.m_ViewportHeight=std::max(1.f,height);
        view.m_ViewMatrix=k.m_Pose.ToInverseMatrixWithScale();
        view.m_ProjectionMatrix=Math::Matrix4x4::PerspectiveFovLH(k.m_Fov,
            view.m_ViewportWidth/view.m_ViewportHeight,k.m_Near,k.m_Far);
        view.m_ViewProjectionMatrix=view.m_ViewMatrix*view.m_ProjectionMatrix;
        view.m_PreviousViewProjectionMatrix=view.m_ViewProjectionMatrix;
        return view;
    }

    bool LevelSequence::HasKeys() const noexcept
    {
        return std::ranges::any_of(m_Tracks,[](const auto& track){return !track.m_Muted && !track.m_Keys.empty();});
    }

    double LevelSequence::PlaybackFrame(double seconds,bool loop) const noexcept
    {
        const double frame=seconds*m_Rate;
        if(!std::isfinite(frame) || frame<0) return 0;
        if(loop) return std::min(double(m_LastFrame),std::fmod(frame,double(m_LastFrame+1)));
        return std::min(frame,double(m_LastFrame));
    }

    void SequenceTrack::SetKey(const SequenceKey& key)
    {
        auto it=std::ranges::lower_bound(m_Keys,key.m_Frame,{},&SequenceKey::m_Frame);
        if(it!=m_Keys.end() && it->m_Frame==key.m_Frame) *it=key;
        else m_Keys.insert(it,key);
    }

    bool SequenceTrack::MoveKey(int from,int to,bool copy)
    {
        if(to<0 || from==to || std::ranges::binary_search(m_Keys,to,{},&SequenceKey::m_Frame)) return false;
        auto it=std::ranges::lower_bound(m_Keys,from,{},&SequenceKey::m_Frame);
        if(it==m_Keys.end() || it->m_Frame!=from) return false;
        auto key=*it;
        if(!copy) m_Keys.erase(it);
        key.m_Frame=to;
        SetKey(key);
        return true;
    }

    std::optional<SequenceKey> SequenceTrack::Sample(double frame) const noexcept
    {
        if(m_Muted || m_Keys.empty() || !std::isfinite(frame)) return std::nullopt;
        const auto right=std::ranges::upper_bound(m_Keys,frame,{},&SequenceKey::m_Frame);
        if(right==m_Keys.begin()) return m_Keys.front();
        const auto& a=*(right-1);
        if(right==m_Keys.end() || a.m_Blend==Blend::Hold || frame==a.m_Frame) return a;
        const auto& b=*right;
        auto mix=(frame-a.m_Frame)/double(b.m_Frame-a.m_Frame);
        if(a.m_Blend==Blend::Smooth) mix=mix*mix*(3.-2.*mix);
        SequenceKey key=a;
        key.m_Pose=Math::Transform::Blend(a.m_Pose,b.m_Pose,mix);
        key.m_Fov=std::lerp(a.m_Fov,b.m_Fov,mix);
        key.m_Near=std::lerp(a.m_Near,b.m_Near,mix);
        key.m_Far=std::lerp(a.m_Far,b.m_Far,mix);
        return key;
    }

    std::string LevelSequence::Serialize() const
    {
        Validate(*this);
        Value::Array tracks,markers;
        for(const auto& row:m_Tracks)
        {
            Value::Array keys;
            for(const auto& k:row.m_Keys)
            {
                const auto p=k.m_Pose.GetLocation(),s=k.m_Pose.GetScale();
                const auto q=k.m_Pose.GetRotation();
                Value::Object entry{
                    {"Frame",Value::FromInt64(k.m_Frame)},{"Blend",Value::FromString(Name(k.m_Blend))},
                    {"Pose",Array({p.X(),p.Y(),p.Z(),q.X(),q.Y(),q.Z(),q.W(),s.X(),s.Y(),s.Z()})}};
                if(row.IsCamera()) entry.emplace("Lens",Array({k.m_Fov,k.m_Near,k.m_Far}));
                keys.push_back(Value::FromObject(std::move(entry)));
            }
            tracks.push_back(Value::FromObject({
                {"Target",Value::FromString(row.IsCamera()?"Camera":row.m_Actor.ToString())},
                {"Name",Value::FromString(row.m_Name)},{"Muted",Value::FromBool(row.m_Muted)},
                {"Keys",Value::FromArray(std::move(keys))}}));
        }
        for(const auto& marker:m_Markers)
            markers.push_back(Value::FromObject({{"Frame",Value::FromInt64(marker.m_Frame)},
                                                 {"Name",Value::FromString(marker.m_Name)}}));
        auto bytes=Json::Write(Value::FromObject({
            {"Version",Value::FromInt64(1)},{"Scene",Value::FromString(m_Scene.ToString())},
            {"FramesPerSecond",Value::FromInt64(m_Rate)},{"EndFrame",Value::FromInt64(m_LastFrame)},
            {"Tracks",Value::FromArray(std::move(tracks))},{"Markers",Value::FromArray(std::move(markers))}}),true);
        Check(bytes.size()<=MaxFileBytes,"sequence file exceeds 8 MiB");
        return bytes;
    }

    LevelSequence LevelSequence::Parse(std::string_view bytes,Guid expectedScene)
    {
        Check(bytes.size()<=MaxFileBytes,"sequence file exceeds 8 MiB");
        const auto parsed=Json::Parse(bytes,"Level sequence");
        Check(parsed.HasValue(),"invalid JSON");
        const auto& root=parsed.GetValue();
        Check(Integer(root,"Version")==1,"unsupported version");
        Check(Field(root,"Scene",ValueType::String).GetString()==expectedScene.ToString(),"scene ID mismatch");
        LevelSequence clip;
        clip.m_Scene=expectedScene;
        clip.m_Rate=Integer(root,"FramesPerSecond");
        clip.m_LastFrame=Integer(root,"EndFrame");
        for(const auto& row:Field(root,"Tracks",ValueType::Array).GetArray())
        {
            SequenceTrack track;
            const auto& target=Field(row,"Target",ValueType::String).GetString();
            if(target!="Camera")
            {
                const auto id=Scene::SceneObjectId::Parse(target);
                Check(id && id.GetValue().IsValid(),"invalid actor ID");
                track.m_Actor=id.GetValue();
            }
            track.m_Name=Field(row,"Name",ValueType::String).GetString();
            track.m_Muted=Field(row,"Muted",ValueType::Bool).GetBool();
            for(const auto& item:Field(row,"Keys",ValueType::Array).GetArray())
            {
                SequenceKey k;
                k.m_Frame=Integer(item,"Frame");
                const auto& mode=Field(item,"Blend",ValueType::String).GetString();
                Check(mode=="Linear" || mode=="Hold" || mode=="Smooth","unknown interpolation");
                k.m_Blend=mode=="Linear"?Blend::Linear:mode=="Hold"?Blend::Hold:Blend::Smooth;
                const auto& a=Field(item,"Pose",ValueType::Array).GetArray();
                Check(a.size()==10,"expected position, rotation and scale");
                k.m_Pose=Math::Transform({Number(a[0]),Number(a[1]),Number(a[2])},
                    {Number(a[3]),Number(a[4]),Number(a[5]),Number(a[6])},{Number(a[7]),Number(a[8]),Number(a[9])});
                if(track.IsCamera())
                {
                    const auto& lens=Field(item,"Lens",ValueType::Array).GetArray();
                    Check(lens.size()==3,"expected field of view and near/far planes");
                    k.m_Fov=Number(lens[0]); k.m_Near=Number(lens[1]); k.m_Far=Number(lens[2]);
                }
                track.m_Keys.push_back(k);
            }
            clip.m_Tracks.push_back(std::move(track));
        }
        for(const auto& marker:Field(root,"Markers",ValueType::Array).GetArray())
            clip.m_Markers.push_back({Integer(marker,"Frame"),Field(marker,"Name",ValueType::String).GetString()});
        Validate(clip);
        return clip;
    }
}
