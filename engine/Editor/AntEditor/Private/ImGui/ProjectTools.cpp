#include "EditorSceneDialogs.h"
#include "Actor.h"
#include "EditorAssetViewer.h"
#include <algorithm>
#include <unordered_set>
#include "IO/AtomicFileWriter.h"
#include "Serialization/Json.h"

#include <fstream>
#include <stdexcept>

namespace Ant::Editor
{
    namespace fs=std::filesystem;
    namespace
    {
        using Preset=EditorSceneDialogs::Preset;
        using Value=Json::Value;
        Value InterfaceSettings(const EditorAppearance& appearance)
        {
            if(!appearance.Valid()) throw std::runtime_error("Invalid display preferences");
            return Value::FromObject({
                {"Theme",Value::FromInt64(appearance.theme)},{"Accent",Value::FromInt64(appearance.accent)},
                {"Scale",Value::FromInt64(appearance.scale)},{"Labels",Value::FromBool(appearance.showLabels)},
                {"Hints",Value::FromBool(appearance.showHints)},{"FrameRate",Value::FromBool(appearance.showFrameRate)},
                {"ToolRail",Value::FromBool(appearance.showRail)}
            });
        }

        EditorAppearance ReadInterface(const Value& source)
        {
            if(source.GetType()!=Json::ValueType::Object) throw std::runtime_error("Invalid display settings");
            const auto& values=source.GetObject();
            const auto number=[&](const char* key){
                const auto value=values.at(key).ReadInt();
                if(!value) throw std::runtime_error("Expected a display option");
                return value.GetValue();
            };
            const auto flag=[&](const char* key,bool defaultValue){
                const auto it=values.find(key);
                if(it==values.end()) return defaultValue;
                if(it->second.GetType()!=Json::ValueType::Bool) throw std::runtime_error("Invalid display flag");
                return it->second.GetBool();
            };
            EditorAppearance appearance{number("Theme"),number("Accent"),number("Scale"),
                flag("Labels",true),flag("Hints",true),flag("FrameRate",false),flag("ToolRail",true)};
            if(!appearance.Valid()) throw std::runtime_error("Invalid display preferences");
            return appearance;
        }

        Value NavSettings(const EditorNavigation& options)
        {
            if(!options.Valid()) throw std::runtime_error("Invalid editor navigation preferences");
            return Value::FromObject({
                {"Sensitivity",Value::FromInt64(options.sensitivity)},{"InvertLook",Value::FromBool(options.invertLook)},
                {"InvertWheel",Value::FromBool(options.invertWheel)},{"SmoothFocus",Value::FromBool(options.smoothFocus)},
                {"FrameLimit",Value::FromUInt64(options.frameLimit)}
            });
        }

        EditorNavigation ReadNavigation(const Value& source)
        {
            if(source.GetType()!=Json::ValueType::Object) throw std::runtime_error("Invalid navigation settings");
            const auto& values=source.GetObject();
            const auto sensitivity=values.at("Sensitivity").ReadInt();
            const auto limit=values.at("FrameLimit").ReadInt();
            if(!sensitivity || !limit) throw std::runtime_error("Expected camera settings");
            const auto flag=[&](const char* name){
                const auto& value=values.at(name);
                if(value.GetType()!=Json::ValueType::Bool) throw std::runtime_error("Invalid navigation flag");
                return value.GetBool();
            };
            EditorNavigation options{sensitivity.GetValue(),flag("InvertLook"),flag("InvertWheel"),
                                    flag("SmoothFocus"),static_cast<unsigned>(limit.GetValue())};
            if(!options.Valid()) throw std::runtime_error("Invalid navigation preferences");
            return options;
        }

        Value Hotkeys(const EditorBindings& map)
        {
            Value::Object pairs;
            for(std::size_t i=0;i<EditorBindings::Count;++i)
            {
                const auto action=static_cast<EditorAction>(i);
                if(map.Customized(action))
                    pairs.emplace(EditorBindings::Commands[i].id,Value::FromString(map.Label(action)));
            }
            return Value::FromObject(std::move(pairs));
        }

        EditorBindings ReadHotkeys(const Value& source)
        {
            if(source.GetType()!=Json::ValueType::Object) throw std::runtime_error("Invalid shortcut map");
            const auto& values=source.GetObject();
            std::array<std::string,EditorBindings::Count> keys;
            std::size_t matched=0;
            for(std::size_t i=0;i<keys.size();++i)
            {
                const auto& spec=EditorBindings::Commands[i];
                if(const auto it=values.find(spec.id);it!=values.end())
                {
                    if(it->second.GetType()!=Json::ValueType::String) throw std::runtime_error("Invalid binding");
                    keys[i]=it->second.GetString();
                    ++matched;
                }
                else keys[i]=spec.shortcut;
            }
            EditorBindings map;
            if(matched!=values.size() || !map.Restore(std::move(keys))) throw std::runtime_error("Invalid keyboard shortcuts");
            return map;
        }

        Value Serialize(const Preset& p)
        {
            auto flag=[](bool value){return Value::FromBool(value);};
            auto integer=[](int value){return Value::FromInt64(value);};
            const auto& v=p.view;
            Value::Array assets;
            for(const auto& path:p.tabs) assets.push_back(Value::FromString(path));
            return Value::FromObject({
                {"Layout",integer(int(p.layout))},{"Quad",flag(p.four)},{"Lighting",flag(p.light)},
                {"Left",flag(p.sidebarLeft)},{"Side",integer(p.side)},{"Details",integer(p.inspector)},
                {"Content",integer(p.content)},{"Tabs",Value::FromArray(std::move(assets))},
                {"Translation",integer(v.translation)},{"Rotation",integer(v.rotation)},{"Speed",integer(v.speed)},
                {"Local",flag(v.local)},{"Snap",flag(v.snap)},{"Grid",flag(v.grid)},{"Axes",flag(v.axes)},
                {"Icons",flag(v.icons)},{"Bounds",flag(v.bounds)},{"GridOpacity",integer(v.gridOpacity)}
            });
        }
        bool ValidName(std::string_view name)
        {
            return !name.empty() && name.size()<=96 && name.find("##")==name.npos &&
                name.find_first_not_of(' ')!=name.npos &&
                std::ranges::none_of(name,[](unsigned char c){return c<32;});
        }
        Preset ParseWorkspace(const Value& raw)
        {
            if(raw.GetType()!=Json::ValueType::Object) throw std::runtime_error("Invalid workspace");
            const auto& obj=raw.GetObject();
            const auto integer=[&](const char* key,int low,int high,bool zero=false){
                auto data=obj.at(key).ReadInt();
                if(!data || (!(zero && !data.GetValue()) && (data.GetValue()<low || data.GetValue()>high)))
                    throw std::runtime_error("Invalid workspace range");
                return data.GetValue();
            };
            const auto flag=[&](const char* key){
                const auto& item=obj.at(key);
                if(item.GetType()!=Json::ValueType::Bool) throw std::runtime_error("Invalid view option");
                return item.GetBool();
            };
            Preset p;
            p.layout=EditorLayout(integer("Layout",0,3));
            p.four=flag("Quad");p.light=flag("Lighting");p.sidebarLeft=flag("Left");
            p.side=integer("Side",110,610,true);
            p.inspector=integer("Details",165,850);
            p.content=integer("Content",125,680,true);
            auto& v=p.view;
            v.translation=integer("Translation",0,3);v.rotation=integer("Rotation",0,3);
            v.speed=integer("Speed",20,4200);v.local=flag("Local");v.snap=flag("Snap");
            v.grid=flag("Grid");v.icons=flag("Icons");v.axes=flag("Axes");v.bounds=flag("Bounds");
            if(obj.contains("GridOpacity")) v.gridOpacity=integer("GridOpacity",10,160);
            const auto& list=obj.at("Tabs");
            if(list.GetType()!=Json::ValueType::Array || list.GetArray().size()>32)
                throw std::runtime_error("Invalid workspace tab list");
            for(auto& item:list.GetArray())
            {
                if(item.GetType()!=Json::ValueType::String || item.GetString().size()>4096)
                    throw std::runtime_error("Invalid workspace tab");
                p.tabs.push_back(item.GetString());
            }
            return p;
        }
    }

    EditorSceneDialogs::Preset EditorSceneDialogs::CapturePreset() const
    {
        Preset state;
        state.layout=Layout();
        state.four=m_QuadView;
        state.light=m_LightingPanel;
        state.sidebarLeft=m_SidebarLeft;
        state.view=m_ViewOptions;
        for(const auto& tab:m_Context.AssetViewer().Tabs())
        {
            if(state.tabs.size()>=32) break;
            state.tabs.push_back(tab.path);
        }
        return state;
    }

    Status EditorSceneDialogs::StorePreset(std::string name,Preset state,bool overwrite)
    {
        if(!ValidName(name)) return Status::Failure("Enter a workspace name without control characters or ##");
        if(!overwrite && m_Presets.contains(name)) return Status::Failure("That workspace name is in use");
        if(!m_Presets.contains(name) && m_Presets.size()>=24)
            return Status::Failure("This project has 24 saved workspaces");
        try {state=ParseWorkspace(Serialize(state));}
        catch(const std::exception& ex){return Status::Failure(ex.what());}
        m_Presets.insert_or_assign(name,std::move(state));
        SaveProjectTools();
        return Status::Success();
    }

    Status EditorSceneDialogs::RestorePreset(const std::string& name)
    {
        if(m_Context.IsPlaying() || m_Context.GetDocument().IsTransactionActive() || m_Context.IsInspectingAsset())
            return Status::Failure("Return to the level and finish the active edit first");
        auto it=m_Presets.find(name);
        if(it==m_Presets.end()) return Status::Failure("Unknown workspace");
        const auto& p=it->second;
        SetLayout(p.layout,false);
        m_Context.Timeline().Close();
        m_Painting=false;
        m_LightingPanel=p.light;
        m_QuadView=p.four;
        m_RestoreView=m_ViewOptions=p.view;
        m_SidebarLeft=p.sidebarLeft;
        m_RebuildLayout=p;
        std::size_t unavailable=0;
        for(const auto& path:p.tabs)
            if(!m_Context.AssetViewer().RememberTab(path)) ++unavailable;
        if(unavailable) m_Notification=std::to_string(unavailable)+" workspace assets unavailable";
        return Status::Success();
    }

    Status EditorSceneDialogs::DeletePreset(const std::string& name)
    {
        if(!m_Presets.erase(name)) return Status::Failure("Unknown workspace");
        if(m_StartupPreset==name) m_StartupPreset.clear();
        SaveProjectTools();
        return Status::Success();
    }

    const EditorSceneDialogs::ActorSets& EditorSceneDialogs::Selections() const
    {
        static const ActorSets empty;
        const auto found=m_Selections.find(m_Context.GetDocument().GetSceneId().ToString());
        return found==m_Selections.end()?empty:found->second;
    }

    Status EditorSceneDialogs::SaveSelection(std::string name,bool replace)
    {
        auto& doc=m_Context.GetDocument();
        if(!doc.IsOpen() || doc.IsTransactionActive() || m_Context.IsPlaying())
            return Status::Failure("Finish the active edit or play session first");
        const auto first=name.find_first_not_of(" \t");
        if(first==std::string::npos) return Status::Failure("Enter a name for the selection");
        name=name.substr(first,name.find_last_not_of(" \t")-first+1);
        if(name.size()>96 || name.find("##")!=std::string::npos || std::ranges::any_of(name,[](unsigned char x){return x<32;}))
            return Status::Failure("Use a shorter name without control characters or ##");
        auto ids=doc.GetSelectedActorIds();
        if(ids.empty()) return Status::Failure("Select the actors to remember");
        if(ids.size()>10000) return Status::Failure("A selection set can contain up to 10,000 actors");
        const auto level=doc.GetSceneId().ToString();
        auto& sets=m_Selections[level];
        if(sets.contains(name) && !replace) return Status::Failure("A selection with this name already exists");
        if(sets.size()>=64 && !sets.contains(name)) return Status::Failure("This level already has 64 selection sets");
        sets.insert_or_assign(std::move(name),std::move(ids));
        SaveProjectTools();
        return Status::Success();
    }

    Status EditorSceneDialogs::DeleteSelection(const std::string& name)
    {
        auto it=m_Selections.find(m_Context.GetDocument().GetSceneId().ToString());
        if(it==m_Selections.end() || !it->second.erase(name)) return Status::Failure("Selection not found");
        if(it->second.empty()) m_Selections.erase(it);
        SaveProjectTools();
        return Status::Success();
    }

    Status EditorSceneDialogs::RecallSelection(const std::string& name,SelectionOp op)
    {
        auto& doc=m_Context.GetDocument();
        if(!doc.IsOpen() || doc.IsTransactionActive() || m_Context.IsPlaying())
            return Status::Failure("Finish the active edit or play session first");
        const auto& sets=Selections();
        const auto it=sets.find(name);
        if(it==sets.end()) return Status::Failure("This selection belongs to a different level");
        const auto& registry=m_Context.GetWorld().GetSceneObjectRegistry();
        ActorList found;
        std::unordered_set<Scene::SceneObjectId> members;
        for(const auto& id:it->second)
        {
            if(!registry.ResolveActor(id).IsResolved()) continue;
            if(members.insert(id).second) found.push_back(id);
        }
        if(found.empty()) return Status::Failure("None of the saved actors are present in this level");
        const auto prior=doc.GetSelectedActorIds();
        ActorList ordered;
        if(op!=SelectionOp::Replace)
            for(auto id:prior) if(!members.contains(id)) ordered.push_back(id);
        if(op!=SelectionOp::Subtract) ordered.insert(ordered.end(),found.begin(),found.end());
        std::vector<Scene::ActorHandle> handles;
        handles.reserve(ordered.size());
        for(auto id:ordered)
            if(const auto* actor=registry.ResolveActor(id).m_Actor) handles.push_back(actor->GetHandle());
        auto& selection=m_Context.GetSelection();
        if(handles.empty()) selection.Clear();
        else
        {
            const auto active=handles.back();
            handles.pop_back();
            selection.SetSelectedActors(active,std::move(handles));
        }
        if(found.size()!=it->second.size())
            m_Notification=std::to_string(it->second.size()-found.size())+" saved actors are missing";
        return Status::Success();
    }

    void EditorSceneDialogs::SyncProjectTools()
    {
        const auto& project=m_Context.GetProjectContext();
        if(project.GetProjectRoot().empty()) return;
        const auto path=project.GetProjectRoot()/"Saved/Editor/AntEditorTools.json";
        if(path==m_PreferencePath)
        {
            ProcessSettings(false);
            return;
        }
        FlushProjectTools();
        m_PreferencePath=path;
        m_PreferenceDigest.clear();
        m_Context.m_Appearance={};
        m_Context.m_Navigation={};
        m_Context.m_Performance.m_FrameLimit=0;
        m_Bindings={};
        m_BindingIssue.clear();
        m_BindingEdit=EditorAction::Count;
        m_KeyboardSearch.fill(0);
        m_PreferencePage=0;
        m_ShowPreferences=false;
        m_LastPackage={};
        if(m_PlayStatus.m_PackageOnly) m_PlayStatus={};
        m_RebuildLayout.reset();m_RestoreView.reset();
        m_ViewOptions={};m_QuadView=m_SidebarLeft=m_StartSection=false;
        m_CameraSpeed=5.f;
        m_Presets.clear();m_StartupPreset.clear();
        m_PlaceFavorites.clear();
        m_FoldedByLevel.clear();m_Selections.clear();
        m_AssetFavorites.clear();m_PropertyFavorites.clear();
        m_Collections.clear();m_SavedSearches.clear();
        m_RecentTools.clear();
        m_PlaceFilter.fill(0);
        m_ContentFilter.clear();m_PaintMaterial={};m_Painting=false;
        m_PlaceCategory=0;
        m_PlaceRequest.clear();
        StopPlacement();
        m_RevealAsset.clear();
        m_PreferenceProblem.clear();
        m_ContentDrawer=m_FocusAssetSearch=false;
        m_ShowPlace=m_PinContent=m_PlaceGrid=m_AlignSurface=false;
        m_ShowBounds=m_ShowSources=true;
        m_ContentView={};
        m_Utility.clear();
        m_FocusPanel.clear();
        m_TabOrder.clear();
        try
        {
            const auto workspace=m_Context.TakeFirstWorkspace();
            if(!fs::exists(path))
            {
                if(workspace!=FirstWorkspace::Level)
                {
                    Preset initial;
                    initial.layout=workspace==FirstWorkspace::Building?EditorLayout::Build:EditorLayout::Level;
                    initial.view.grid=m_Context.ShouldStartWithGrid();
                    initial.four=workspace==FirstWorkspace::FourViews;
                    initial.light=workspace==FirstWorkspace::Lighting;
                    m_StartupPreset=initial.four?"Four views":initial.light?"Lighting":"Build";
                    if(auto saved=StorePreset(m_StartupPreset,initial);saved)
                        (void)RestorePreset(m_StartupPreset);
                }
                return;
            }
            if(fs::file_size(path)>4*1024*1024) throw std::runtime_error("Invalid workspace size");
            std::ifstream in(path,std::ios::binary);
            const std::string data{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
            m_PreferenceDigest=IO::AtomicFileWriter::ComputeFingerprint(data).ToHexString();
            auto parsed=Json::Parse(data,"AntEditorTools.json");
            if(!parsed || parsed.GetValue().GetType()!=Json::ValueType::Object)
                throw std::runtime_error("Invalid workspace JSON");
            const auto& obj=parsed.GetValue().GetObject();
            const auto version=obj.at("Version").ReadInt();
            if(!version || version.GetValue()!=1) throw std::runtime_error("Unknown workspace version");
            if(const auto it=obj.find("Interface");it!=obj.end())
                m_Context.m_Appearance=ReadInterface(it->second);
            if(const auto it=obj.find("Navigation");it!=obj.end())
            {
                m_Context.m_Navigation=ReadNavigation(it->second);
                m_Context.m_Performance.m_FrameLimit=m_Context.m_Navigation.frameLimit;
            }
            if(const auto it=obj.find("Shortcuts");it!=obj.end()) m_Bindings=ReadHotkeys(it->second);
            auto restore=[&](const char* key,auto& list){
                const auto& field=obj.at(key);
                if(field.GetType()!=Json::ValueType::Array) throw std::runtime_error("Invalid workspace list");
                for(const auto& entry:field.GetArray())
                {
                    if(entry.GetType()!=Json::ValueType::String || entry.GetString().size()>4096)
                        throw std::runtime_error("Invalid workspace entry");
                    list.insert(list.end(),entry.GetString());
                }
            };
            restore("Tools",m_PlaceFavorites);
            restore("Assets",m_AssetFavorites);
            if(obj.contains("Properties")) restore("Properties",m_PropertyFavorites);
            restore("Recent",m_RecentTools);
            if(m_RecentTools.size()>12) m_RecentTools.resize(12);
            if(const auto raw=obj.find("Collections");raw!=obj.end())
            {
                if(raw->second.GetType()!=Json::ValueType::Object) throw std::runtime_error("Invalid collection list");
                for(const auto& [name,list]:raw->second.GetObject())
                {
                    if(!ValidName(name) || list.GetType()!=Json::ValueType::Array)
                        throw std::runtime_error("Invalid collection");
                    auto& members=m_Collections[name];
                    for(const auto& item:list.GetArray())
                    {
                        if(item.GetType()!=Json::ValueType::String || item.GetString().size()>4096)
                            throw std::runtime_error("Invalid collection member");
                        members.insert(item.GetString());
                    }
                }
            }
            if(const auto raw=obj.find("Queries");raw!=obj.end())
            {
                if(raw->second.GetType()!=Json::ValueType::Object) throw std::runtime_error("Invalid query list");
                for(const auto& [name,query]:raw->second.GetObject())
                {
                    if(!ValidName(name) || query.GetType()!=Json::ValueType::String || query.GetString().size()>255)
                        throw std::runtime_error("Invalid saved query");
                    m_SavedSearches.emplace(name,query.GetString());
                }
            }
            if(const auto presets=obj.find("Presets");presets!=obj.end())
            {
                if(presets->second.GetType()!=Json::ValueType::Object || presets->second.GetObject().size()>24)
                    throw std::runtime_error("Invalid workspace list");
                for(const auto& [name,raw]:presets->second.GetObject())
                {
                    if(!ValidName(name)) throw std::runtime_error("Invalid name");
                    m_Presets.emplace(name,ParseWorkspace(raw));
                }
                if(auto slot=obj.find("OpenWorkspace");slot!=obj.end())
                {
                    if(slot->second.GetType()!=Json::ValueType::String) throw std::runtime_error("Invalid default");
                    if(m_Presets.contains(slot->second.GetString())) m_StartupPreset=slot->second.GetString();
                }
            }
            if(const auto selections=obj.find("SelectionSets");selections!=obj.end())
            {
                if(selections->second.GetType()!=Json::ValueType::Object)
                    throw std::runtime_error("Invalid selection sets");
                for(const auto& [level,value]:selections->second.GetObject())
                {
                    if(value.GetType()!=Json::ValueType::Object || value.GetObject().size()>64)
                        throw std::runtime_error("Invalid level selection list");
                    for(const auto& [name,items]:value.GetObject())
                    {
                        if(name.empty() || name.size()>96 || items.GetType()!=Json::ValueType::Array ||
                           items.GetArray().empty() || items.GetArray().size()>10000)
                            throw std::runtime_error("Invalid saved selection");
                        auto& ids=m_Selections[level][name];
                        for(const auto& item:items.GetArray())
                        {
                            Scene::SceneObjectId id;
                            if(item.GetType()!=Json::ValueType::String ||
                               !Scene::SceneObjectId::TryParse(item.GetString(),id) || !id.IsValid())
                                throw std::runtime_error("Invalid saved actor ID");
                            ids.push_back(id);
                        }
                    }
                }
            }
            if (auto settings=obj.find("Workspace");settings!=obj.end())
            {
                if (settings->second.GetType()!=Json::ValueType::Object)
                    throw std::runtime_error("Invalid workspace settings");
                const auto& values=settings->second.GetObject();
                const auto read=[&](const char* key,bool initial) {
                    const auto it=values.find(key);
                    if (it==values.end()) return initial;
                    if (it->second.GetType()!=Json::ValueType::Bool)
                        throw std::runtime_error("Invalid workspace flag");
                    return it->second.GetBool();
                };
                m_ShowPlace=read("Place",false);
                m_PinContent=read("Pinned",false);
                m_PlaceGrid=read("Tiles",false);
                m_ShowSources=read("Sources",true);
                const auto number=[&](const char* key,int value,int min,int max) {
                    const auto it=values.find(key);
                    if(it==values.end()) return value;
                    const auto v=it->second.ReadInt();
                    if(!v || v.GetValue()<min || v.GetValue()>max)
                        throw std::runtime_error("Invalid Content Browser setting");
                    return v.GetValue();
                };
                m_ContentView={number("AssetSize",126,84,220),number("AssetSort",0,0,4),
                    read("AssetGrid",true),read("AssetLabels",true),read("AssetInfo",true)};
                m_ShowBounds=read("Bounds",true);
                m_AlignSurface=read("Align",false);
                if (const auto it=values.find("Folded");it!=values.end())
                {
                    if (it->second.GetType()!=Json::ValueType::Object)
                        throw std::runtime_error("Invalid folded folder state");
                    for (const auto& [level,paths]:it->second.GetObject())
                    {
                        if (paths.GetType()!=Json::ValueType::Array)
                            throw std::runtime_error("Invalid folder list");
                        auto& folders=m_FoldedByLevel[level];
                        for (const auto& entry:paths.GetArray())
                        {
                            if (entry.GetType()!=Json::ValueType::String || entry.GetString().size()>256)
                                throw std::runtime_error("Invalid folder path");
                            folders.insert(entry.GetString());
                        }
                    }
                }
            }
            if(!m_StartupPreset.empty()) (void)RestorePreset(m_StartupPreset);
        }
        catch(const std::exception&)
        {
            m_Presets.clear();m_StartupPreset.clear();
            m_PlaceFavorites.clear();
            m_AssetFavorites.clear();m_PropertyFavorites.clear();
            m_Collections.clear();m_SavedSearches.clear();
            m_RecentTools.clear();
            m_FoldedByLevel.clear();m_Selections.clear();
            m_ShowPlace=m_PinContent=m_PlaceGrid=m_AlignSurface=false;
            m_ShowSources=m_ShowBounds=true;
            m_ContentView={};
            m_Context.m_Appearance={};
            m_Context.m_Navigation={};
            m_Context.m_Performance.m_FrameLimit=0;
            m_Bindings={};
            // An unknown format must not be clobbered by a subsequent placement.
            m_PreferenceProblem="Could not read Saved/Editor/AntEditorTools.json. Changes will apply to this session only.";
        }
    }

    namespace
    {
        using PreferenceWrite=Ant::Result<std::string,std::string>;

        PreferenceWrite WriteSettings(const fs::path& file,const std::string& expected,const std::string& bytes)
        {
            using namespace IO;
            const auto digest=AtomicFileWriter::ComputeFingerprint(bytes).ToHexString();
            if(digest==expected) return PreferenceWrite::Success(digest);
            fs::create_directories(file.parent_path());
            auto prepared=AtomicFileWriter::Prepare({.m_TargetPath=file,.m_Content=bytes,
                .m_Operation=expected.empty()?AtomicFileOperation::InstallIfAbsent:AtomicFileOperation::ReplaceExisting});
            if(!prepared) return PreferenceWrite::Failure("Could not prepare workspace preferences.");
            if(!expected.empty() && prepared.GetValue().GetEvidence().m_Baseline.m_Content.ToHexString()!=expected)
                return PreferenceWrite::Failure("Workspace changed on disk. Reopen the project to reload it.");
            const auto result=AtomicFileWriter::Commit(std::move(prepared.GetValue()));
            if(!result.m_Result.IsCommitted()) return PreferenceWrite::Failure("Workspace write failed.");
            return PreferenceWrite::Success(digest);
        }
    }

    EditorSceneDialogs::~EditorSceneDialogs()
    {
        FlushProjectTools();
    }

    void EditorSceneDialogs::FlushProjectTools()
    {
        ProcessSettings(true);
    }

    void EditorSceneDialogs::ProcessSettings(bool wait)
    {
        using namespace std::chrono;
        try
        {
            const auto finish=[&](PreferenceWrite result) {
                if(result) m_PreferenceDigest=std::move(result.GetValue());
                else
                {
                    m_PreferenceProblem=result.GetError();
                    m_QueuedSettings.clear();
                }
            };
            if(m_WritingSettings.valid())
            {
                if(!wait && m_WritingSettings.wait_for(milliseconds(0))!=std::future_status::ready) return;
                finish(m_WritingSettings.get());
            }
            if(m_QueuedSettings.empty() || !m_PreferenceProblem.empty()) return;
            if(!wait && steady_clock::now()<m_WriteAfter) return;
            // Copy no references to panels, active scene or project into the
            // worker. There is one in-flight write and at most one successor.
            auto bytes=std::exchange(m_QueuedSettings,{});
            if(wait) finish(WriteSettings(m_PreferencePath,m_PreferenceDigest,bytes));
            else m_WritingSettings=std::async(std::launch::async,WriteSettings,
                m_PreferencePath,m_PreferenceDigest,std::move(bytes));
        }
        catch(const std::exception&)
        {
            m_QueuedSettings.clear();
            m_PreferenceProblem="Could not save workspace preferences. Changes will apply to this session only.";
        }
    }

    void EditorSceneDialogs::QueueProjectTools()
    {
        CaptureSettings(false);
    }

    void EditorSceneDialogs::SaveProjectTools()
    {
        CaptureSettings(true);
    }

    void EditorSceneDialogs::CaptureSettings(bool wait)
    {
        if(m_PreferencePath.empty() || !m_PreferenceProblem.empty()) return;
        try
        {
            const auto list=[](const auto& values){
                Json::Value::Array array;
                for(const auto& item:values) array.push_back(Json::Value::FromString(item));
                return Json::Value::FromArray(std::move(array));
            };
            Json::Value::Object collections,queries;
            for(const auto& [name,members]:m_Collections) collections.emplace(name,list(members));
            for(const auto& [name,filter]:m_SavedSearches) queries.emplace(name,Json::Value::FromString(filter));
            Json::Value::Object presets;
            for(const auto& [name,preset]:m_Presets) presets.emplace(name,Serialize(preset));
            Json::Value::Object selections;
            for(const auto& [level,sets]:m_Selections)
            {
                Json::Value::Object entries;
                for(const auto& [name,ids]:sets)
                {
                    Json::Value::Array members;
                    for(auto id:ids) members.push_back(Json::Value::FromString(id.ToString()));
                    entries.emplace(name,Json::Value::FromArray(std::move(members)));
                }
                selections.emplace(level,Json::Value::FromObject(std::move(entries)));
            }
            Json::Value::Object folded;
            for (const auto& [level,paths]:m_FoldedByLevel) folded.emplace(level,list(paths));
            auto data=Json::Write(Json::Value::FromObject({
                {"Version",Json::Value::FromInt64(1)},{"Tools",list(m_PlaceFavorites)},
                {"Interface",InterfaceSettings(m_Context.m_Appearance)},
                {"Navigation",NavSettings(m_Context.m_Navigation)},{"Shortcuts",Hotkeys(m_Bindings)},
                {"Assets",list(m_AssetFavorites)},{"Recent",list(m_RecentTools)},{"Properties",list(m_PropertyFavorites)},
                {"Collections",Json::Value::FromObject(std::move(collections))},
                {"Queries",Json::Value::FromObject(std::move(queries))},
                {"Presets",Json::Value::FromObject(std::move(presets))},
                {"OpenWorkspace",Json::Value::FromString(m_StartupPreset)},
                {"SelectionSets",Json::Value::FromObject(std::move(selections))},
                {"Workspace",Json::Value::FromObject({
                    {"Folded",Json::Value::FromObject(std::move(folded))},
                    {"Place", Json::Value::FromBool(m_ShowPlace)}, {"Pinned", Json::Value::FromBool(m_PinContent)},
                    {"Tiles", Json::Value::FromBool(m_PlaceGrid)}, {"Sources", Json::Value::FromBool(m_ShowSources)},
                    {"AssetSize",Json::Value::FromInt64(m_ContentView.tile)},{"AssetSort",Json::Value::FromInt64(m_ContentView.sort)},
                    {"AssetGrid",Json::Value::FromBool(m_ContentView.grid)},{"AssetLabels",Json::Value::FromBool(m_ContentView.labels)},
                    {"AssetInfo",Json::Value::FromBool(m_ContentView.info)},
                    {"Align", Json::Value::FromBool(m_AlignSurface)}, {"Bounds", Json::Value::FromBool(m_ShowBounds)}
                })}}));
            if(data.size()>4*1024*1024) throw std::runtime_error("Workspace preference limit exceeded");
            m_QueuedSettings=std::move(data);
            m_WriteAfter=std::chrono::steady_clock::now()+std::chrono::milliseconds(280);
            ProcessSettings(wait);
        }
        catch(const std::exception&)
        {
            m_PreferenceProblem="Could not save workspace preferences. Changes will apply to this session only.";
        }
    }
}
