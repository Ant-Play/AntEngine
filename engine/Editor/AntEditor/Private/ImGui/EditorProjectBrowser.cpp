#include "EditorProjectBrowser.h"
#include "EditorProjectLoad.h"
#include <cmath>
#include <cstdio>

#include "EditorContext.h"
#include "EditorProjectImage.h"
#include "EditorUI.h"
#include "EditorImGuiTrace.h"
#include "EditorThumbnails.h"
#include "EditorSceneDocument.h"
#include "IO/AtomicFileWriter.h"
#include "RuntimePackage.h"
#include "Serialization/Json.h"

#include <cctype>
#include <sstream>
#include <fstream>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <deque>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#include <imgui_internal.h>
#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>
#ifdef GetObject
#undef GetObject
#endif
#endif

namespace Ant::Editor
{
    namespace fs = std::filesystem;

    namespace
    {
        fs::path FromUtf8(std::string_view text)
        {
            return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
        }

        std::string ToUtf8(const fs::path& path)
        {
            const auto text = path.u8string();
            return std::string(text.begin(), text.end());
        }
    }

    fs::path EditorProjectBrowser::NewProjectFile(const fs::path& parent, std::string_view name)
    {
        if (parent.empty() || name.empty() || name.front() == ' ' || name.back() == ' ' || name.back() == '.' ||
            name.find_first_of("<>:\"/\\|?*") != name.npos ||
            std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }))
            return {};
        auto stem = std::string(name.substr(0, name.find('.')));
        while (!stem.empty() && stem.back() == ' ') stem.pop_back();
        for (auto& c : stem) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
            (stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) &&
             stem.back() >= '1' && stem.back() <= '9')) return {};
        const auto folder = FromUtf8(name);
        if (folder.has_parent_path() || folder.has_root_path()) return {};
        return parent / folder / FromUtf8(std::string(name) + ".antproject");
    }

    Ant::Status EditorProjectBrowser::Activate(EditorContext& context, const Request& request)
    {
        if (request.m_File.empty())
            return Ant::Status::Failure("Choose a project file or enter a valid project name and folder.");
        if (request.m_bCreate) return context.CreateProject(request.m_File,false,request.m_Template,request.m_Workspace);
        auto opened = context.OpenProject(request.m_File);
        if (!opened.IsValid()) return Ant::Status::Failure(opened.GetErrorMessage());
        return context.GetDocument().OpenStartup();
    }

    void EditorProjectBrowser::LoadRecent(fs::path history)
    {
        m_History = std::move(history);
        m_OnlyPinned=false;
        m_RefreshRows=true;
        LoadPins();
        m_bLocalList=false;
        m_Recent.clear();
        std::error_code ec;
        if (fs::file_size(m_History, ec) > 65536 || ec) return;
        std::ifstream input(m_History);
        std::string line;
        while (m_Recent.size() < 12 && std::getline(input, line))
        {
            if (line.empty() || line.size() >= m_File.size()) continue;
            try
            {
                auto file = FromUtf8(line).lexically_normal();
                if (file.is_absolute() && file.extension() == ".antproject" &&
                    std::ranges::find(m_Recent, file) == m_Recent.end())
                    m_Recent.push_back(std::move(file));
            }
            catch (const fs::filesystem_error&) { continue; }
        }
        if (!m_Recent.empty())
        {
            if (fs::is_regular_file(m_Recent.front(),ec))
            {
                const auto recent=ToUtf8(m_Recent.front());
                if(recent.size()<m_File.size()) std::memcpy(m_File.data(),recent.c_str(),recent.size()+1);
                m_bCreate=false;
            }
            const auto last = ToUtf8(m_Recent.front().parent_path().parent_path());
            if (last.size() < m_Folder.size()) std::memcpy(m_Folder.data(), last.c_str(), last.size()+1);
        }
    }

    Ant::Status EditorProjectBrowser::BrowseProjects(const fs::path& directory)
    {
        std::error_code ec;
        const auto root=fs::absolute(directory,ec).lexically_normal();
        if(ec || !fs::is_directory(root,ec)) return Ant::Status::Failure("Choose a project directory");
        std::vector<fs::path> list;
        const auto scan=[&](const fs::path& path,bool children,auto&& self)->void {
            std::error_code error;
            for(fs::directory_iterator it(path,fs::directory_options::skip_permission_denied,error),end;
                !error && it!=end;it.increment(error))
            {
                std::error_code status;
                if(it->path().extension()==".antproject" && it->is_regular_file(status) && !status)
                    list.push_back(it->path());
                else if(children && !it->is_symlink(status) && it->is_directory(status) && !status)
                    self(it->path(),false,self);
            }
        };
        scan(root,true,scan);
        if(list.empty()) return Ant::Status::Failure("No project files in this directory or its immediate children");
        std::ranges::sort(list);
        m_Discovered=std::move(list);
        m_FolderLibrary=root;
        m_OnlyPinned=false;
        m_RefreshRows=true;
        m_Search.fill(0);
        m_Error.clear();
        m_bLocalList=true;
        m_bCreate=false;
        m_File.fill(0);
        const auto first=ToUtf8(m_Discovered.front());
        if(first.size()<m_File.size()) std::memcpy(m_File.data(),first.c_str(),first.size()+1);
        return Ant::Status::Success();
    }

    void EditorProjectBrowser::LoadPins()
    {
        m_Pinned.clear();
        m_PinDigest.clear();
        if(m_History.empty()) return;
        try
        {
            auto file=m_History;
            file+=".pins";
            std::error_code ec;
            if(!fs::exists(file,ec)) return;
            if(fs::file_size(file,ec)>256*1024 || ec)
                throw std::runtime_error("Invalid project pins");
            std::ifstream input(file,std::ios::binary);
            if(!input) throw std::runtime_error("Cannot read project pins");
            const std::string bytes{std::istreambuf_iterator<char>(input),{}};
            std::istringstream lines(bytes);
            std::vector<fs::path> pins;
            for(std::string line;std::getline(lines,line);)
            {
                if(!line.empty() && line.back()=='\r') line.pop_back();
                if(line.empty()) continue;
                const auto path=FromUtf8(line).lexically_normal();
                if(!path.is_absolute() || path.extension()!=".antproject" || line.size()>=m_File.size() ||
                    line.find('\0')!=line.npos || pins.size()>=48)
                    throw std::runtime_error("Invalid pinned project");
                if(std::ranges::find(pins,path)==pins.end()) pins.push_back(path);
            }
            m_PinDigest=Ant::IO::AtomicFileWriter::ComputeFingerprint(bytes).ToHexString();
            m_Pinned=std::move(pins);
        }
        catch(const std::exception&) {m_Error="Could not read pinned projects. The original list was kept.";}
    }

    bool EditorProjectBrowser::IsPinned(const fs::path& file) const
    {
        return std::ranges::find(m_Pinned,file.lexically_normal())!=m_Pinned.end();
    }

    Ant::Status EditorProjectBrowser::SetPinned(const fs::path& file,bool pinned)
    {
        using namespace Ant::IO;
        try
        {
            const auto path=file.lexically_normal();
            const auto value=ToUtf8(path);
            if(!path.is_absolute() || path.extension()!=".antproject" || value.size()>=m_File.size() ||
                value.find_first_of("\r\n")!=value.npos || value.find('\0')!=value.npos)
                return Status::Failure("Select a project file");
            if(IsPinned(path)==pinned) return Status::Success();
            auto pins=m_Pinned;
            if(pinned)
            {
                if(pins.size()>=48) return Status::Failure("Unpin a project before adding another");
                pins.insert(pins.begin(),path);
            }
            else std::erase(pins,path);
            if(!m_History.empty())
            {
                auto target=m_History;
                target+=".pins";
                fs::create_directories(target.parent_path());
                std::string bytes;
                for(const auto& item:pins) bytes+=ToUtf8(item)+'\n';
                const auto digest=AtomicFileWriter::ComputeFingerprint(bytes).ToHexString();
                auto prepared=AtomicFileWriter::Prepare({.m_TargetPath=target,.m_Content=bytes,
                    .m_Operation=m_PinDigest.empty()?AtomicFileOperation::InstallIfAbsent:AtomicFileOperation::ReplaceExisting});
                if(!prepared || (!m_PinDigest.empty() &&
                    prepared.GetValue().GetEvidence().m_Baseline.m_Content.ToHexString()!=m_PinDigest))
                    return Status::Failure("Cannot update pinned projects. Reload the list and try again.");
                if(!AtomicFileWriter::Commit(std::move(prepared.GetValue())).m_Result.IsCommitted())
                    return Status::Failure("Could not save pinned projects");
                m_PinDigest=digest;
            }
            m_Pinned=std::move(pins);
            m_RefreshRows=true;
            return Status::Success();
        }
        catch(const std::exception&) {return Status::Failure("Could not change pinned projects");}
    }

    void EditorProjectBrowser::SaveRecent() const
    {
        if (m_History.empty()) return;
        std::error_code ec;
        fs::create_directories(m_History.parent_path(), ec);
        if (ec) return;
        std::string bytes;
        for (const auto& path : m_Recent) bytes += ToUtf8(path) + '\n';
        using namespace Ant::IO;
        (void)AtomicFileWriter::Write({.m_TargetPath=m_History, .m_Content=bytes,
            .m_Operation=fs::exists(m_History,ec) ? AtomicFileOperation::ReplaceExisting : AtomicFileOperation::InstallIfAbsent});
    }

    void EditorProjectBrowser::Remember(const fs::path& file)
    {
        if (m_History.empty() || !file.is_absolute() || file.extension() != ".antproject") return;
        const auto path = file.lexically_normal();
        m_RefreshRows=true;
        std::erase(m_Recent, path);
        m_Recent.insert(m_Recent.begin(), path);
        if (m_Recent.size() > 12) m_Recent.resize(12);
        SaveRecent();
    }

#if defined(_WIN32)
    namespace
    {
        struct Destination
        {
            std::string issue;
            std::string suggestion;
            bool pending=false;
        };

        Destination CheckDestination(const fs::path& target)
        {
            try
            {
                std::error_code ec;
                const auto folder=target.parent_path();
                if(fs::exists(folder,ec))
                {
                    const auto available=fs::is_directory(folder,ec) && fs::is_empty(folder,ec);
                    if(ec) return {"Cannot read the destination folder."};
                    if(!available)
                    {
                        Destination result{"Folder already in use."};
                        const auto name=ToUtf8(target.stem());
                        const auto root=folder.parent_path();
                        for(int i=2;i<=99;++i)
                        {
                            const auto next=name+std::to_string(i);
                            if(next.size()>=256) break;
                            const auto alternative=EditorProjectBrowser::NewProjectFile(root,next);
                            if(alternative.empty()) break;
                            if(!fs::exists(alternative.parent_path(),ec))
                            {
                                if(!ec) result.suggestion=next;
                                break;
                            }
                        }
                        return result;
                    }
                }
                if(ec) return {"Check the folder path and permissions."};
                // The selected parent may not exist yet. Never try to create
                // folders while the user is still editing the project name.
                const auto parent=folder.parent_path();
                if(fs::exists(parent,ec) && !fs::is_directory(parent,ec))
                    return {"The location must be a folder."};
                if(ec) return {"Cannot read the project location."};
                return {};
            }
            catch(const std::exception&) {return {"Check the project location."};}
        }
    }

    // The renderer releases registered textures during shutdown, before this owner dies.
    struct EditorProjectBrowser::Previews
    {
        EditorThumbnails m_Thumbnails;
        // Keep disk IO and PNG decoding off the browser's input thread.
        // All GPU uploads remain on the frame thread, and recycled slots
        // discard results tagged with an earlier generation.
        struct Cover
        {
            fs::path file;
            ImTextureData texture;
            ImVec2 size{};
            std::uint64_t generation=0;
            int touched=-1;
            bool missing=false;
            std::string version,startup;
        };
        struct Job {fs::path file;std::size_t index;std::uint64_t generation;};
        struct Result {Job job;ProjectImage image;bool missing;std::string version,startup;};
        static constexpr std::size_t Hero=12;
        std::array<Cover,Hero+1> m_Covers;
        std::mutex m_Mutex;
        std::condition_variable_any m_Ready;
        std::deque<Job> m_Jobs;
        std::deque<Result> m_Results;
        // Coalesce path edits. Disk access, including directory checks on
        // slow volumes, runs outside the UI lock and the UI thread.
        fs::path m_Destination;
        Destination m_Status;
        std::uint64_t m_Version=0;
        bool m_CheckQueued=false,m_Probing=false;
        double m_LastCheck=-1.;

        Destination Inspect(const fs::path& candidate)
        {
            if(!m_Decoder.joinable()) m_Decoder=std::jthread([this](std::stop_token stop){Decode(stop);});
            const auto now=ImGui::GetTime();
            std::lock_guard lock(m_Mutex);
            if(m_Destination!=candidate || (!m_Probing && now-m_LastCheck>=2.0))
            {
                if(m_Destination!=candidate) m_Status={{},{},true};
                m_Destination=candidate;
                m_LastCheck=now;
                m_CheckQueued=m_Probing=true;
                ++m_Version;
                m_Ready.notify_one();
            }
            return m_Status;
        }

        std::jthread m_Decoder;

        void Invalidate()
        {
            std::lock_guard lock(m_Mutex);
            m_Jobs.clear(); m_Results.clear();
            m_Destination.clear();m_Status={};m_Probing=m_CheckQueued=false;++m_Version;
            for(auto& slot:m_Covers)
            {
                ++slot.generation;
                slot.file.clear();
                slot.size={};
                slot.missing=false;
                slot.version.clear();slot.startup.clear();
                slot.touched=-1;
            }
        }
        void BeginFrame()
        {
            std::deque<Result> results;
            {
                std::lock_guard lock(m_Mutex);
                results.swap(m_Results);
            }
            for (auto& result:results)
            {
                auto& slot=m_Covers[result.job.index];
                if (slot.generation!=result.job.generation) continue;
                slot.missing=result.missing;
                slot.version=std::move(result.version);slot.startup=std::move(result.startup);
                const auto& image=result.image;
                if(image.m_Pixels.empty()) continue;
                const unsigned extent=result.job.index==Hero ? 1280u : 384u;
                auto& sheet=slot.texture;
                if(!sheet.Pixels)
                {
                    sheet.Create(ImTextureFormat_RGBA32,extent,extent);
                    std::memset(sheet.Pixels,0,sheet.GetSizeInBytes());
                    ImGui::RegisterUserTexture(&sheet);
                }
                const float scale=std::min(1.f,float(extent)/std::max(image.m_Width,image.m_Height));
                const auto width=std::max(1u,unsigned(image.m_Width*scale));
                const auto height=std::max(1u,unsigned(image.m_Height*scale));
                slot.size={float(width),float(height)};
                for(unsigned y=0;y<height;++y)
                {
                    const auto* row=image.m_Pixels.data()+4*std::size_t(y*image.m_Height/height)*image.m_Width;
                    auto* dst=static_cast<unsigned char*>(sheet.GetPixelsAt(0,y));
                    if(width==image.m_Width) std::memcpy(dst,row,4*width);
                    else
                        for(unsigned x=0;x<width;++x)
                            std::memcpy(dst+x*4,row+4*(x*image.m_Width/width),4);
                }
                if(sheet.Status==ImTextureStatus_OK)
                {
                    sheet.Updates.clear();
                    sheet.UpdateRect={0xffff,0xffff,0,0};
                }
                ImTextureDataQueueUpload(&sheet,0,0,width,height);
            }
        }

        void Decode(std::stop_token stop)
        {
            while(!stop.stop_requested())
            {
                std::unique_lock lock(m_Mutex);
                if(!m_Ready.wait(lock,stop,[&]{return m_CheckQueued || !m_Jobs.empty();}) || stop.stop_requested()) return;
                if(m_CheckQueued)
                {
                    const auto version=m_Version;
                    const auto path=m_Destination;
                    m_CheckQueued=false;
                    lock.unlock();
                    auto result=CheckDestination(path);
                    lock.lock();
                    if(version==m_Version)
                    {
                        m_Status=std::move(result);
                        m_Probing=false;
                    }
                    continue;
                }
                auto job=std::move(m_Jobs.front());
                m_Jobs.pop_front();
                lock.unlock();
                std::error_code ec;
                const bool missing=!fs::is_regular_file(job.file,ec);
                auto image=missing ? ProjectImage{} : LoadEditorCover(job.file.parent_path());
                std::string version,startup;
                if(!missing && job.index==Hero && fs::file_size(job.file,ec)<256*1024 && !ec)
                {
                    try
                    {
                        std::ifstream stream(job.file,std::ios::binary);
                        const std::string bytes{std::istreambuf_iterator<char>(stream),{}};
                        const auto metadata=Json::Parse(bytes,".antproject");
                        if(metadata && metadata.GetValue().GetType()==Json::ValueType::Object)
                        {
                            const auto& fields=metadata.GetValue().GetObject();
                            const auto read=[&](const char* key){
                                const auto it=fields.find(key);
                                return it!=fields.end() && it->second.GetType()==Json::ValueType::String?
                                    it->second.GetString():std::string{};
                            };
                            version=read("EngineVersion");
                            startup=read("StartupScene");
                        }
                    }
                    catch(const std::exception&) {version.clear();startup.clear();}
                }
                lock.lock();
                m_Results.push_back({std::move(job),std::move(image),missing,std::move(version),std::move(startup)});
            }
        }
        bool DrawCover(const fs::path& file,ImVec2 start,ImVec2 size,bool large=true,bool* missing=nullptr)
        {
            if(file.empty()) return false;
            std::size_t index=Hero;
            if(!large)
            {
                index=0;
                for(std::size_t n=0;n<Hero;++n)
                {
                    if(file==m_Covers[n].file) {index=n;break;}
                    if(m_Covers[n].touched<m_Covers[index].touched) index=n;
                }
            }
            auto& cover=m_Covers[index];
            if(cover.file!=file)
            {
                if(cover.touched==ImGui::GetFrameCount()) return false;
                cover.file=file;
                cover.size={};
                cover.missing=false;
                cover.version.clear();cover.startup.clear();
                if(!m_Decoder.joinable()) m_Decoder=std::jthread([this](std::stop_token stop){Decode(stop);});
                std::lock_guard lock(m_Mutex);
                std::erase_if(m_Jobs,[&](const auto& pending){return pending.index==index;});
                Job job{file,index,++cover.generation};
                if(large) m_Jobs.push_front(std::move(job)); else m_Jobs.push_back(std::move(job));
                m_Ready.notify_one();
            }
            if(missing) *missing=cover.missing;
            cover.touched=ImGui::GetFrameCount();
            if(cover.size.x<1 || cover.size.y<1) return false;
            const float scale=std::max(size.x/cover.size.x,size.y/cover.size.y);
            const float span=2.f*float(cover.texture.Width);
            const ImVec2 mid{cover.size.x/span,cover.size.y/span};
            const ImVec2 extent{(size.x/scale-1)/span,(size.y/scale-1)/span};
            ImGui::GetWindowDrawList()->AddImageRounded(cover.texture.GetTexRef(),start,{start.x+size.x,start.y+size.y},
                {mid.x-extent.x,mid.y-extent.y},{mid.x+extent.x,mid.y+extent.y},IM_COL32_WHITE,large?7.f:4.f);
            return true;
        }
        std::array<ImTextureData, GameTemplates.size()> m_Images;
        void Load(GameTemplate kind, const char* name)
        {
            constexpr int width = 1920, height = 1080;
            const auto path = Ant::Game::GetExecutablePath().parent_path() / "Templates/Games" / name;
            std::ifstream input(path,std::ios::binary);
            constexpr std::string_view header = "P6\n1920 1080\n255\n";
            std::string line(header.size(), ' ');
            if (!input.read(line.data(),line.size()) || line != header) return;
            std::vector<unsigned char> rgb(width*height*3);
            if (!input.read(reinterpret_cast<char*>(rgb.data()),rgb.size())) return;
            auto& texture = m_Images[static_cast<int>(kind)];
            texture.Create(ImTextureFormat_RGBA32,width,height);
            for (int i=0;i<width*height;++i)
            {
                std::memcpy(texture.Pixels+4*i,rgb.data()+3*i,3);
                texture.Pixels[4*i+3]=255;
            }
            ImGui::RegisterUserTexture(&texture);
        }
    };

    EditorThumbnails* EditorProjectBrowser::Thumbnails() noexcept
    {
        return m_Previews ? &m_Previews->m_Thumbnails : nullptr;
    }

    void EditorProjectBrowser::PrepareInterface(const EditorAppearance& settings)
    {
        if(!ImGui::GetCurrentContext()) return;
        const auto scale=settings.scale==0 && m_Window?
            std::round(GetDpiForWindow(static_cast<HWND>(m_Window))*(20.f/96.f))/20.f :
            settings.scale>0 ? float(settings.scale)*.01f : 1.f;
        ImGui::GetIO().DisplayFramebufferScale={scale,scale};
        UI::ApplyTheme(settings);
    }

    Status EditorProjectBrowser::CheckInterfaceFrame()
    {
        auto* ui=ImGui::GetCurrentContext();
        if(!ui || !ui->ErrorCountCurrentFrame) return Status::Success();
        const auto& log=ui->DebugLogBuf;
        const auto tail=std::max(0,log.size()-1600);
        return Status::Failure("ImGui reported "+std::to_string(ui->ErrorCountCurrentFrame)+
            " error(s) in frame "+std::to_string(ui->FrameCount)+"   "+(log.c_str()+tail));
    }

    void EditorProjectBrowser::ConfigureFonts(bool browser)
    {
        if (!ImGui::GetCurrentContext()) return;
        UI::ApplyTheme();
        if (ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures)
        {
            m_Previews = Ant::MakeUnique<Previews>();
            m_Previews->Load(GameTemplate::FirstPerson,"FirstPerson.ppm");
            m_Previews->Load(GameTemplate::ThirdPerson,"ThirdPerson.ppm");
        }
        wchar_t root[MAX_PATH]{};
        const auto length = GetWindowsDirectoryW(root, MAX_PATH);
        if (!length || length >= MAX_PATH) return;
        const auto fonts = fs::path(root) / "Fonts";
        auto& io = ImGui::GetIO();
        std::error_code ec;
        const auto ui = fonts / "segoeui.ttf";
        if (!fs::is_regular_file(ui, ec)) return;
        const float size = browser ? 18.f : 17.f;
        if (auto* regular = io.Fonts->AddFontFromFileTTF(ToUtf8(ui).c_str(), size))
        {
            io.FontDefault = regular;
            const auto cjk = fonts / "msyh.ttc";
            if (fs::is_regular_file(cjk, ec))
            {
                ImFontConfig merge;
                merge.MergeMode = true;
                io.Fonts->AddFontFromFileTTF(ToUtf8(cjk).c_str(), size, &merge);
            }
            const auto bold=fonts / "seguisb.ttf";
            if (fs::is_regular_file(bold,ec) && io.Fonts->AddFontFromFileTTF(ToUtf8(bold).c_str(),size) &&
                fs::is_regular_file(cjk,ec))
            {
                ImFontConfig merge;
                merge.MergeMode=true;
                io.Fonts->AddFontFromFileTTF(ToUtf8(cjk).c_str(),size,&merge);
            }
        }
    }

    void EditorProjectBrowser::Browse(bool folder,bool library)
    {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(init))
        {
            m_Error = "The Windows file dialog is unavailable. Enter the path below.";
            return;
        }
        struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
        using Microsoft::WRL::ComPtr;
        ComPtr<IFileOpenDialog> picker;
        DWORD options = 0;
        const COMDLG_FILTERSPEC types[] = {{L"AntEngine project", L"*.antproject"}};
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picker))) ||
            FAILED(picker->GetOptions(&options)) ||
            FAILED(picker->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST |
                                      (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST))) ||
            (!folder && FAILED(picker->SetFileTypes(1, types))))
        {
            m_Error = "Could not open the Windows file dialog. You can paste the path instead.";
            return;
        }
        picker->SetTitle(library?L"Find AntEngine projects in a folder":folder ? L"Choose a parent folder for the new project" : L"Open an AntEngine project");
        const auto shown = picker->Show(static_cast<HWND>(m_Window));
        if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        ComPtr<IShellItem> item;
        PWSTR native = nullptr;
        if (FAILED(shown) || FAILED(picker->GetResult(&item)) ||
            FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &native)))
        {
            m_Error = "Choose a local folder or project file.";
            return;
        }
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(native, CoTaskMemFree);
        if(library)
        {
            const auto status=BrowseProjects(path.get());
            if(!status) m_Error=status.GetError();
            else
            {
                m_Search.fill(0);
                m_Error.clear();
                if(m_Previews) m_Previews->Invalidate();
            }
            return;
        }
        const auto selected = ToUtf8(path.get());
        auto& destination = folder ? m_Folder : m_File;
        if (selected.size() >= destination.size())
        {
            m_Error = "The selected path is too long.";
            return;
        }
        std::memcpy(destination.data(), selected.c_str(), selected.size() + 1);
        m_Error.clear();
        if (!folder) m_Pending = Request{FromUtf8(selected), false};
    }

    void EditorProjectBrowser::DrawOpening()
    {
        using namespace UI;
        const auto s=m_Opening->Progress();
        const auto* vp=ImGui::GetMainViewport();
        const auto size=vp->Size;
        const float u=std::clamp(std::min(size.x/1140.f,size.y/690.f),.52f,1.8f);
        const float w=std::min(944.f,size.x/u-36.f);
        const float h=std::min(574.f,size.y/u-40.f);
        const auto base=ImVec2{vp->Pos.x+std::floor((size.x-w*u)*.5f),vp->Pos.y+std::floor((size.y-h*u)*.5f)};
        ImGui::SetNextWindowSize(size);
        ImGui::SetNextWindowPos(vp->Pos);
        ImGui::PushStyleColor(ImGuiCol_WindowBg,Canvas);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
        ImGui::Begin("##opening",nullptr,ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoDecoration|
            ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
        auto& draw=*ImGui::GetWindowDrawList();
        const auto at=[&](float x,float y){return ImVec2{base.x+x*u,base.y+y*u};};
        const auto text=[&](float x,float y,float px,ImU32 color,const char* label,bool strong=false,float span=0){
            Text(draw,at(x,y),px*u,color,label,strong,span*u);
        };
        if(m_Previews) m_Previews->BeginFrame();
        const float landscape=h-195;
        draw.AddRectFilled(at(0,0),at(w,h),Surface,10*u);
        draw.AddRectFilled(at(0,0),at(w,landscape),Deep,10*u,ImDrawFlags_RoundCornersTop);
        bool image=m_Previews && m_Previews->DrawCover(s.project,at(0,0),{w*u,landscape*u});
        if(!image && m_Previews && m_Opening->Creating())
        {
            auto& cover=m_Previews->m_Images[static_cast<std::size_t>(m_Opening->Template())];
            if(cover.Pixels)
            {
                const auto half=landscape/w*(16.f/9.f)*.5f;
                draw.AddImageRounded(cover.GetTexRef(),at(0,0),at(w,landscape),{0,.5f-half},{1,.5f+half},
                    IM_COL32_WHITE,10*u,ImDrawFlags_RoundCornersTop);
                image=true;
            }
        }
        if(!image)
        {
            draw.PushClipRect(at(0,0),at(w,landscape),true);
            for(int k=-23;k<=23;++k)
                for(float slope:{-.43f,.43f})
                    draw.AddLine(at(0,landscape*.46f+41*k-w*slope*.5f),
                        at(w,landscape*.46f+41*k+w*slope*.5f),IM_COL32(142,197,249,33),u);
            Icon(draw,Glyph::Mark,at(w*.5f,landscape*.47f),136*u,Ink);
            draw.PopClipRect();
        }
        const auto shade=IM_COL32(8,12,20,232),clear=IM_COL32(8,12,20,0);
        draw.AddRectFilledMultiColor(at(0,landscape*.4f),at(w,landscape),clear,clear,shade,shade);
        draw.AddRectFilled(at(21,19),at(173,61),shade,6*u);
        Icon(draw,Glyph::Mark,at(47,39),27*u,Ink);
        text(70,27,22,Ink,"AntEditor",true);
        text(29,landscape-75,43,Ink,ToUtf8(s.project.stem()).c_str(),true,w-80);
        draw.AddRect(at(0,0),at(w,h),Hairline,10*u);
        const auto line=landscape+36;
        const auto active=s.phase==EditorProjectLoad::Phase::Ready?2:s.phase==EditorProjectLoad::Phase::Opening?1:0;
        const char* labels[]={m_Opening->Creating()?"Create project":"Index content","Open level","Prepare renderer"};
        for(int i=0;i<3;++i)
        {
            const float x=43.f+i*(w-66)/3;
            if(i<active) Icon(draw,Glyph::Check,at(x,line),21*u,Lime);
            else if(i==active)
            {
                draw.AddCircle(at(x,line),10*u,Border,26,2*u);
                const auto start=static_cast<float>(ImGui::GetTime()*4.);
                draw.PathArcTo(at(x,line),10*u,start,start+4.4f,22);
                draw.PathStroke(PrimaryText,0,2.6f*u);
            }
            else draw.AddCircle(at(x,line),8*u,Border,24,2*u);
            text(x+21,line-11,19,i==active?Ink:i<active?Caption:Muted,labels[i],i==active);
            if(i<2) draw.AddLine(at(x+175,line),at(x+(w-66)/3-32,line),Border,u);
        }
        draw.AddLine(at(30,line+33),at(w-30,line+33),Border,u);
        const auto caption=s.cancelling?std::string("Cancelling after the current asset"):
            active==2?std::string("Starting the level viewport"):active==0?std::string("Preparing workspace"):
            s.asset.empty()?std::string("Reading level data"):s.asset;
        text(32,line+53,21,Ink,caption.c_str(),true,w-246);
        char detail[128];
        std::snprintf(detail,sizeof(detail),"%.1f s      /      %zu indexed      /      %zu loaded",s.seconds,s.scanned,s.loaded);
        text(32,line+88,17,Muted,detail,false,w-221);
        if(s.canCancel && !s.cancelling)
        {
            ImGui::SetCursorScreenPos(at(w-152,line+62));
            if(Action("cancel",Glyph::Close,"Cancel","Cancel opening    Esc",Caption,Fill::Raised,122*u,false,37*u) ||
                ImGui::IsKeyPressed(ImGuiKey_Escape,false))
                (void)m_Opening->Cancel();
        }
        ImGui::End();
    }

    void EditorProjectBrowser::Draw(const Ant::DebugUI::DebugUIFrameContext&)
    {
        if(m_Opening) DrawOpening();
        else DrawBrowser(false);
    }

    void EditorProjectBrowser::DrawPicker(std::optional<bool> create)
    {
        if (create)
        {
            m_bCreate=*create;
            if(m_Previews) m_Previews->Invalidate();
            m_Error.clear();
            ImGui::OpenPopup("Switch project");
        }
        if (ImGui::IsPopupOpen("Switch project")) DrawBrowser(true);
    }

    void EditorProjectBrowser::RebuildRows()
    {
        m_RefreshRows=false;
        const auto& projects=m_OnlyPinned?m_Pinned:m_bLocalList?m_Discovered:m_Recent;
        m_Rows.clear();
        m_Rows.reserve(projects.size());
        for(std::size_t i=0;i<projects.size();++i)
        {
            const auto& file=projects[i];
            auto path=ToUtf8(file);
            if(m_Search[0] && !ImStristr(path.c_str(),nullptr,m_Search.data(),nullptr)) continue;
            const auto folder=file.parent_path();
            auto tail="... / "+ToUtf8(folder.parent_path().filename())+" / "+ToUtf8(folder.filename());
            m_Rows.push_back({i,std::move(path),ToUtf8(file.stem()),ToUtf8(folder),std::move(tail),IsPinned(file)});
        }
        std::stable_sort(m_Rows.begin(),m_Rows.end(),[&](const auto& a,const auto& b){
            if(a.pinned!=b.pinned) return a.pinned;
            if(m_ProjectSort==0) return false;
            const auto cmp=ImStricmp(a.name.c_str(),b.name.c_str());
            return m_ProjectSort==2?cmp>0:cmp<0;
        });
        if(std::ranges::find(m_Rows,m_File.data(),&ProjectRow::path)==m_Rows.end())
        {
            m_File.fill(0);
            if(!m_Rows.empty() && m_Rows.front().path.size()<m_File.size())
                std::memcpy(m_File.data(),m_Rows.front().path.c_str(),m_Rows.front().path.size()+1);
        }
    }

    void EditorProjectBrowser::DrawBrowser(bool modal)
    {
        using namespace UI;
        const auto* viewport=ImGui::GetMainViewport();
        const auto size=viewport->Size;
        const float u=std::clamp(std::min(size.x/1280.f,size.y/720.f),.55f,2.5f);
        const float height=std::max(size.y,720*u);
        const float width=std::max(size.x,1280*u);
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0.f);
        ImGui::PushStyleColor(ImGuiCol_PopupBg,Canvas);
        ImGui::PushStyleColor(ImGuiCol_WindowBg,Canvas);
        const auto flags=ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
            ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_HorizontalScrollbar;
        const bool open=modal?ImGui::BeginPopupModal("Switch project",nullptr,flags):ImGui::Begin("AntEditor projects",nullptr,flags);
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        if(m_Previews) m_Previews->BeginFrame();
        if(!open)
        {
            if(!modal) ImGui::End();
            return;
        }
        auto& d=*ImGui::GetWindowDrawList();
        const auto origin=ImGui::GetCursorScreenPos();
        const float top=std::max(0.f,(height-720*u)*.5f);
        // Logical pixels keep the same proportions in the launch window and
        // the in-editor switcher, with room for a more generous wide preview.
        const float W=width/u,H=height/u;
        constexpr float edge=24,rail=214,margin=rail+edge;
        const float settings=std::clamp(W*.284f,344.f,400.f);
        const float x=W-settings-edge;
        const float left=x-margin-22;
        const auto at=[&](float sx,float sy){return ImVec2{origin.x+sx*u,origin.y+sy*u};};
        const auto cursor=[&](float sx,float sy){ImGui::SetCursorScreenPos(at(sx,sy));};
        const auto label=[&](float sx,float sy,const char* text,float point,ImU32 color=Ink,bool strong=false,float span=0.f){
            Text(d,at(sx,sy),point*u,color,text,strong,span*u);
        };
        const auto picture=[&](GameTemplate kind,ImVec2 a,float dx,float dy,float radius){
            const ImVec2 b{a.x+dx,a.y+dy};
            const auto i=static_cast<int>(kind);
            auto* tex=m_Previews?&m_Previews->m_Images[i]:nullptr;
            if(tex && tex->Pixels)
            {
                const float ratio=(dx/dy)/(16.f/9.f);
                const float du=std::min(ratio,1.f)*.5f,dv=std::min(1/ratio,1.f)*.5f;
                d.AddImageRounded(tex->GetTexRef(),a,b,{.5f-du,.5f-dv},{.5f+du,.5f+dv},IM_COL32_WHITE,radius);
                return;
            }
            d.AddRectFilled(a,b,IM_COL32(24,40,64,255),radius);
            d.PushClipRect(a,b,true);
            const ImVec2 centre{a.x+dx*.5f,a.y+dy*.48f};
            const float step=dx/(dx>340*u?16.f:9.f);
            for(int k=-24;k<=24;++k) for(float slope:{-.49f,.49f})
                d.AddLine({a.x,centre.y+step*k-slope*dx/2},{b.x,centre.y+step*k+slope*dx/2},
                    IM_COL32(144,187,236,52),1);
            ModelIcon(d,"Cube",centre,std::min(dx,dy)*.49f);
            d.PopClipRect();
        };
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{12*u,10*u});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,5*u);
        ImGui::PushStyleColor(ImGuiCol_FrameBg,Field);
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,IM_COL32(37,43,51,255));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive,IM_COL32(38,47,60,255));
        ImGui::PushFont(nullptr,18*u);
        d.AddRectFilled(origin,at(W,H),IM_COL32(22,25,31,255));
        d.AddRectFilled(origin,at(W,64),Canvas);
        d.AddRectFilled(at(0,64),at(rail,H),Strip);
        d.AddLine(at(rail,64),at(rail,H),Border);
        d.AddLine(at(0,64),at(W,64),Border);
        Icon(d,Glyph::Mark,at(42,32),34*u,Accent);
        label(71,17,"AntEditor",25,Ink,true);
        d.AddLine(at(rail,17),at(rail,47),Border);
        const auto setPage=[&](bool create){
            m_bCreate=create;
            m_Error.clear();
            if(!create)
            {
                m_RefreshRows=true;
                if(m_Previews) m_Previews->Invalidate();
            }
        };
        const bool command=!ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
            !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId);
        if(command && ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().KeyShift)
        {
            if(ImGui::IsKeyPressed(ImGuiKey_N,false)) setPage(true);
            if(ImGui::IsKeyPressed(ImGuiKey_O,false)) Browse(false);
            if(ImGui::IsKeyPressed(ImGuiKey_Tab,false)) setPage(!m_bCreate);
        }
        auto tab=[&](float offset,float len,const char* name,Glyph glyph,bool create){
            cursor(offset,0);
            if(ImGui::InvisibleButton(name,{len*u,63*u},ImGuiButtonFlags_EnableNav)) setPage(create);
            const bool active=create==m_bCreate;
            if(active || ImGui::IsItemHovered()) d.AddRectFilled(at(offset,9),at(offset+len,54),active?Layer:Surface,6*u);
            const auto tint=active?Ink:Muted;
            Icon(d,glyph,at(offset+22,32),20*u,active?PrimaryText:tint);
            label(offset+41,21,name,18,tint,true);
            ImGui::SetItemTooltip("%s",create?"New project    Ctrl+N":"Switch pages    Ctrl+Tab");
            ImGuiTrace::TraceLastItem("Launcher","Page",name);
        };
        tab(margin,157,"New project",Glyph::Add,true);
        tab(margin+164,160,"My projects",Glyph::Project,false);
        cursor(W-(modal?239:182),14);
        if(Tool("open",Glyph::FolderOpen,"Open project...","Open a project file   Ctrl+O",Fill::Raised,158*u,36*u)) Browse(false);
        if(modal)
        {
            cursor(W-65,15);
            if(Tool("close",Glyph::Close,nullptr,"Cancel   Esc",Fill::Quiet,35*u,34*u) ||
               (!ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape))) ImGui::CloseCurrentPopup();
        }
        const float y0=86+top/u;
        const float end=H-24-top/u;
        const float body=end-y0;
        d.AddRectFilled(at(x,y0),at(W-edge,end),Surface,9*u);
        d.AddRect(at(x,y0),at(W-edge,end),Hairline,9*u);
        const float start=x+21;
        const float w=settings-42;
        bool enter=false;
        if(m_bCreate)
        {
            if(command && ImGui::GetIO().KeyMods==0)
            {
                const auto n=static_cast<int>(GameTemplates.size()),current=static_cast<int>(m_Template);
                if(ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow))
                    m_Template=GameTemplates[(current+1)%n].m_Value;
                if(ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow))
                    m_Template=GameTemplates[(current+n-1)%n].m_Value;
            }
            label(21,y0+3,"Game templates",19,Ink,true);
            constexpr float tileHeight=156;
            constexpr float tileWidth=rail-32;
            for(int k=0;k<int(GameTemplates.size());++k)
            {
                const auto& item=GameTemplates[k];
                const float l=16,ty=y0+42+(tileHeight+14)*k;
                const auto a=at(l,ty),b=at(l+tileWidth,ty+tileHeight);
                cursor(l,ty);
                if(ImGui::InvisibleButton(item.m_Key.data(),{tileWidth*u,tileHeight*u},ImGuiButtonFlags_EnableNav))
                    m_Template=item.m_Value;
                const bool active=m_Template==item.m_Value;
                const bool over=ImGui::IsItemHovered();
                d.AddRectFilled(a,b,active?Deep:over?Hover:Surface,7*u);
                picture(item.m_Value,at(l+5,ty+5),(tileWidth-10)*u,(tileHeight-51)*u,4*u);
                d.AddRect(a,b,active?Accent:over?Muted:Hairline,7*u,0,(active?2.f:1.f)*u);
                const auto type=k==0?Glyph::Cube:k==1?Glyph::Camera:Glyph::Person;
                Icon(d,type,at(l+21,ty+tileHeight-23),18*u,active?PrimaryText:Muted);
                label(l+39,ty+tileHeight-34,item.m_Title,18,active?Ink:Caption,true,tileWidth-46);
                if(active)
                {
                    d.AddCircleFilled(at(l+tileWidth-20,ty+20),10*u,PrimaryButton,20);
                    Icon(d,Glyph::Check,at(l+tileWidth-20,ty+20),14*u,IM_COL32_WHITE);
                }
                ImGui::SetItemTooltip("%s",item.m_Description);
                ImGuiTrace::TraceLastItem("Launcher","Template",item.m_Key);
            }
            Icon(d,Glyph::Arrow,at(29,end-14),16*u,Muted);
            label(47,end-23,"Arrow keys to switch",15,Muted,false,rail-54);
            const auto& item=GameTemplates[static_cast<int>(m_Template)];
            const float preview=body-208;
            const float foot=y0+preview;
            picture(m_Template,at(margin,y0),left*u,preview*u,9*u);
            constexpr auto clear=IM_COL32(10,12,18,0),shade=IM_COL32(8,11,17,235);
            d.AddRectFilledMultiColor(at(margin,foot-156),at(margin+left,foot),clear,clear,shade,shade);
            d.AddRect(at(margin,y0),at(margin+left,foot),Hairline,9*u);
            const float badge=margin+22;
            d.AddRectFilled(at(badge,foot-101),at(badge+116,foot-74),IM_COL32(16,24,36,224),5*u);
            Icon(d,Glyph::Scene,at(badge+16,foot-88),15*u,PrimaryText);
            label(badge+31,foot-97,"Startup",16,Ink,true);
            label(margin+22,foot-69,item.m_Title,42,IM_COL32_WHITE,true,left-42);
            d.AddText(ImGui::GetFont(),19*u,at(margin+1,foot+20),Caption,item.m_Description,nullptr,(left-10)*u);
            const bool blank=m_Template==GameTemplate::Blank,third=m_Template==GameTemplate::ThirdPerson;
            d.AddLine(at(margin,foot+84),at(margin+left,foot+84),Border);
            const auto feature=[&](float col,float row,Glyph glyph,ImU32 color,const char* title,const char* description){
                const float fx=margin+col*left*.5f,fy=foot+103+row*57;
                d.AddRectFilled(at(fx,fy),at(fx+38,fy+38),Layer,6*u);
                Icon(d,glyph,at(fx+19,fy+19),22*u,color);
                label(fx+50,fy-3,title,17,Ink,true,left*.5f-56);
                label(fx+50,fy+19,description,15,Muted,false,left*.5f-56);
            };
            feature(0,0,blank?Glyph::Cube:Glyph::Person,PrimaryText,blank?"Clean level":third?"Kestrel character":"First-person player",
                blank?"Camera and empty stage":third?"Third-person movement":"Eye-level movement");
            feature(1,0,Glyph::Sun,Amber,"Daylight",blank?"Sun and HDR sky":"Lighting and shadows");
            feature(0,1,blank?Glyph::AddActor:Glyph::Play,Lime,blank?"Placement tools":"Play in editor",
                blank?"Build from starter shapes":"Move, jump and land");
            feature(1,1,blank?Glyph::Material:Glyph::File,Violet,blank?"Starter assets":"C# game project",
                blank?"Meshes and materials":"Editable gameplay scripts");
            label(start,y0+20,"Project setup",25,Ink,true);
            label(start,y0+57,m_Template==GameTemplate::Blank?"Windows   /   Direct3D 12":"Windows   /   Direct3D 12   /   C#   .NET 10",15.5f,Muted,false,w);
            d.AddLine(at(start,y0+94),at(start+w,y0+94),Border);
            label(start,y0+113,"Project name",17,Caption,true);
            cursor(start,y0+140);
            ImGui::SetNextItemWidth(w*u);
            enter=ImGui::InputTextWithHint("##project-name","Project name",m_Name.data(),m_Name.size(),
                ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
            if(ImGui::IsItemEdited()) m_Error.clear();
            label(start,y0+270,"Opening workspace",17,Caption,true);
            const float card=(w-10)*.5f;
            constexpr const char* modes[]={"Level","Build","Four views","Lighting"};
            constexpr const char* details[]={"Viewport, Outliner and Details","Placement palette and Content Browser",
                "Perspective and three work planes","Lighting Mixer and light properties"};
            for(int i=0;i<4;++i)
            {
                const float l=start+(i%2)*(card+10),topRow=y0+300+(i/2)*62;
                cursor(l,topRow);
                ImGui::PushID(10+i);
                if(ImGui::InvisibleButton("##initial",{card*u,54*u},ImGuiButtonFlags_EnableNav))
                    m_Workspace=FirstWorkspace(i);
                const bool selected=int(m_Workspace)==i;
                const bool over=ImGui::IsItemHovered();
                d.AddRectFilled(at(l,topRow),at(l+card,topRow+54),selected?Deep:over?Hover:Field,5*u);
                d.AddRect(at(l,topRow),at(l+card,topRow+54),selected?Accent:Hairline,5*u,0,selected?1.5f*u:1.f);
                const auto color=selected?PrimaryText:Muted;
                const auto sketch=[&](float a,float b,float c,float e,ImU32 shade){
                    d.AddRectFilled(at(l+11+a,topRow+16+b),at(l+11+c,topRow+16+e),shade,1.5f*u);
                };
                if(i==3) Icon(d,Glyph::Sun,at(l+26,topRow+27),24*u,selected?Amber:Muted);
                else
                {
                    sketch(23,0,30,9,Muted);sketch(23,11,30,22,Muted);
                    if(i==0) sketch(0,0,21,22,color);
                    if(i==1) {sketch(0,0,5,22,Muted);sketch(7,0,21,14,color);sketch(7,16,21,22,Muted);}
                    if(i==2) for(int j=0;j<4;++j) sketch(11.f*(j%2),12.f*(j/2),11.f*(j%2)+9,12.f*(j/2)+10,color);
                }
                label(l+50,topRow+17,modes[i],16,selected?Ink:Caption,selected,card-52);
                ImGui::SetItemTooltip("%s",details[i]);
                ImGuiTrace::TraceLastItem("Launcher","Workspace",modes[i]);
                ImGui::PopID();
            }
            label(start,y0+427,details[int(m_Workspace)],15,Muted,false,w);
        }
        else
        {
            label(20,y0+3,"Library",19,Ink,true);
            const auto switchSource=[&](bool pins,bool folder) {
                m_OnlyPinned=pins;
                m_bLocalList=folder;
                m_Search.fill(0);
                m_File.fill(0);
                m_Error.clear();
                m_RefreshRows=true;
            };
            const auto source=[&](float y,Glyph icon,const char* text,ImU32 color,bool selected,int count) {
                cursor(12,y);
                const bool click=ImGui::InvisibleButton(text,{(rail-24)*u,43*u},ImGuiButtonFlags_EnableNav);
                if(selected || ImGui::IsItemHovered())
                    d.AddRectFilled(at(12,y),at(rail-12,y+43),selected?Deep:Layer,5*u);
                if(selected) d.AddRectFilled(at(12,y+9),at(15,y+34),Accent,2*u);
                Icon(d,icon,at(36,y+21),20*u,color);
                label(56,y+11,text,17,selected?Ink:Caption,selected,109);
                if(count>=0) label(rail-46,y+12,std::to_string(count).c_str(),15,Muted,false,32);
                ImGuiTrace::TraceLastItem("Launcher","Source",text);
                return click;
            };
            if(source(y0+41,Glyph::History,"Recent",PrimaryText,!m_bLocalList && !m_OnlyPinned,int(m_Recent.size())))
                switchSource(false,false);
            if(source(y0+88,Glyph::Pin,"Pinned",Amber,m_OnlyPinned,int(m_Pinned.size())))
                switchSource(true,false);
            if(!m_FolderLibrary.empty() &&
               source(y0+135,Glyph::Folder,"Local folder",Sea,m_bLocalList,int(m_Discovered.size())))
                switchSource(false,true);
            if(m_bLocalList && !m_FolderLibrary.empty())
            {
                cursor(21,y0+190);
                ImGui::PushTextWrapPos(192*u);
                ImGui::PushFont(nullptr,15*u);
                ImGui::TextDisabled("%s",ToUtf8(m_FolderLibrary.filename()).c_str());
                ImGui::PopFont();
                ImGui::PopTextWrapPos();
            }
            d.AddLine(at(19,end-110),at(rail-19,end-110),Border);
            cursor(16,end-94);
            if(Tool("scan",Glyph::FolderOpen,"Find in folder","Search this folder and its immediate children",
                Fill::Raised,(rail-32)*u,39*u)) Browse(true,true);
            cursor(16,end-44);
            if(Tool("refresh",Glyph::Refresh,"Reload list","Reload project paths and covers",
                Fill::Quiet,(rail-32)*u,39*u))
            {
                if(m_bLocalList)
                {
                    if(auto scanned=BrowseProjects(m_FolderLibrary);!scanned) m_Error=scanned.GetError();
                }
                else if(!m_History.empty())
                {
                    const auto pins=m_OnlyPinned;
                    m_Error.clear();
                    LoadRecent(m_History);
                    m_OnlyPinned=pins;
                    m_bCreate=false;
                }
                if(m_Previews) m_Previews->Invalidate();
                m_RefreshRows=true;
            }

            auto& projects=m_OnlyPinned?m_Pinned:m_bLocalList?m_Discovered:m_Recent;
            const auto heading=m_OnlyPinned?"Pinned projects":m_bLocalList?"Projects in folder":"Recent projects";
            label(margin,y0,heading,26,Ink,true,left-220);
            cursor(margin+left-205,y0+1);
            ImGui::SetNextItemWidth(148*u);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8*u,6*u});
            const char* sortNames[]={m_OnlyPinned?"Pin order":m_bLocalList?"Folder order":"Last opened","Name A to Z","Name Z to A"};
            if(ImGui::BeginCombo("##order",sortNames[m_ProjectSort]))
            {
                for(int i=0;i<3;++i)
                    if(ImGui::Selectable(sortNames[i],m_ProjectSort==i)) {m_ProjectSort=i;m_RefreshRows=true;}
                ImGui::EndCombo();
            }
            ImGui::PopStyleVar();
            cursor(margin+left-44,y0);
            if(Tool("grid",m_ProjectTiles?Glyph::List:Glyph::Grid,nullptr,
                m_ProjectTiles?"List view":"Grid view",Fill::Raised,44*u,34*u)) m_ProjectTiles=!m_ProjectTiles;
            ImGuiTrace::TraceLastItem("Launcher","Library","Switch view");
            cursor(margin,y0+48);
            const bool find=ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F,false);
            const bool query=Search("recent",m_Search.data(),m_Search.size(),"Search names and locations",(left-4)*u,find);
            const bool fromSearch=ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_DownArrow,false);
            const bool acceptSearch=ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Enter,false);
            const bool refresh=m_RefreshRows || query;
            if(refresh) RebuildRows();

            cursor(margin,y0+90);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{12*u,13*u});
            ImGui::PushStyleColor(ImGuiCol_ChildBg,IM_COL32(0,0,0,0));
            ImGui::BeginChild("Projects",{left*u,(body-90)*u});
            ImGui::PopStyleColor();
            auto& list=*ImGui::GetWindowDrawList();
            int remove=-1,pin=-1;
            const float space=ImGui::GetContentRegionAvail().x-6*u;
            const int columns=m_ProjectTiles?std::clamp(int(space/(184*u)),1,6):1;
            const float cell=std::floor((space-12*u*(columns-1))/columns);
            const float thumb=m_ProjectTiles?cell*.56f:68*u;
            const float tile=m_ProjectTiles?thumb+64*u:thumb+16*u;
            const int n=int(m_Rows.size());
            bool reveal=refresh;
            if(refresh) ImGui::SetScrollY(0);
            if(n && (fromSearch || acceptSearch || (command && ImGui::GetIO().KeyMods==0)))
            {
                const auto it=std::ranges::find(m_Rows,m_File.data(),&ProjectRow::path);
                const int current=it==m_Rows.end()?-1:int(it-m_Rows.begin());
                int next=current;
                if(fromSearch) next=0;
                else if(ImGui::IsKeyPressed(ImGuiKey_RightArrow)) ++next;
                else if(ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) --next;
                else if(ImGui::IsKeyPressed(ImGuiKey_DownArrow)) next+=columns;
                else if(ImGui::IsKeyPressed(ImGuiKey_UpArrow)) next-=columns;
                else if(ImGui::IsKeyPressed(ImGuiKey_Home)) next=0;
                else if(ImGui::IsKeyPressed(ImGuiKey_End)) next=n-1;
                else if(acceptSearch || ImGui::IsKeyPressed(ImGuiKey_Enter,false)) enter=current>=0;
                if(next!=current || fromSearch)
                {
                    next=std::clamp(next,0,n-1);
                    const auto& path=m_Rows[next].path;
                    if(path.size()<m_File.size()) std::memcpy(m_File.data(),path.c_str(),path.size()+1);
                    if(fromSearch) { ImGui::ClearActiveID(); ImGui::SetWindowFocus(); }
                    m_Error.clear();
                    reveal=true;
                }
                if(reveal && next>=0)
                {
                    const auto target=(next/columns)*(tile+13*u);
                    if(target<ImGui::GetScrollY()) ImGui::SetScrollY(target);
                    else if(target+tile>ImGui::GetScrollY()+ImGui::GetWindowHeight())
                        ImGui::SetScrollY(target+tile-ImGui::GetWindowHeight()+1);
                }
            }
            ImGuiListClipper clip;
            clip.Begin((n+columns-1)/columns,tile+13*u);
            while(clip.Step())
            for(int j=clip.DisplayStart*columns;j<std::min(clip.DisplayEnd*columns,n);++j)
            {
                const auto& row=m_Rows[j];
                const auto k=int(row.index);
                const auto& file=projects[k];
                const auto& path=row.path;
                if(j%columns) ImGui::SameLine();
                ImGui::PushID(k);
                const auto a=ImGui::GetCursorScreenPos();
                const auto b=ImVec2{a.x+cell,a.y+tile};
                const bool clicked=ImGui::InvisibleButton("##project",{cell,tile},ImGuiButtonFlags_EnableNav);
                ImGuiTrace::TraceLastItem("Launcher","Project",row.name);
                const bool hover=ImGui::IsItemHovered();
                if((clicked || (hover && ImGui::IsMouseDoubleClicked(0))) && path.size()<m_File.size())
                {
                    std::memcpy(m_File.data(),path.c_str(),path.size()+1);
                    m_Error.clear();
                }
                const bool chosen=path==m_File.data();
                bool missing=false;
                if(ImGui::IsItemVisible())
                {
                    list.AddRectFilled(a,b,chosen?Deep:hover?Hover:Surface,7*u);
                    list.AddRect(a,b,chosen?Accent:hover?Muted:Hairline,7*u,0,(chosen?1.7f:1.f)*u);
                    const auto position=ImVec2{a.x+6*u,a.y+(m_ProjectTiles?6:8)*u};
                    const auto dimensions=ImVec2{m_ProjectTiles?cell-12*u:117*u,thumb};
                    if(!m_Previews || !m_Previews->DrawCover(file,position,dimensions,false,&missing))
                    {
                        list.AddRectFilled(position,{position.x+dimensions.x,position.y+dimensions.y},Field,5*u);
                        Icon(list,Glyph::Project,{position.x+dimensions.x*.5f,position.y+dimensions.y*.5f},
                             m_ProjectTiles?40*u:26*u,missing?Amber:Blue);
                    }
                    const float tx=a.x+(m_ProjectTiles?14:140)*u;
                    const float ty=m_ProjectTiles?a.y+thumb+12*u:a.y+17*u;
                    Text(list,{tx,ty},18*u,Ink,row.name.c_str(),true,b.x-tx-22*u);
                    auto shown=row.parent;
                    const float fit=b.x-tx-12*u;
                    if(ImGui::GetFont()->CalcTextSizeA(15*u,FLT_MAX,0,shown.c_str()).x>fit)
                    {
                        const auto tail=file.parent_path();
                        shown=row.tail;
                        if(ImGui::GetFont()->CalcTextSizeA(15*u,FLT_MAX,0,shown.c_str()).x>fit)
                            shown="... / "+ToUtf8(tail.filename());
                    }
                    Text(list,{tx,ty+24*u},15*u,missing?Amber:Muted,missing?"File not found":shown.c_str(),false,fit);
                    if(chosen) Icon(list,Glyph::Check,{b.x-15*u,ty+11*u},15*u,PrimaryText);
                    if(row.pinned)
                    {
                        list.AddCircleFilled({a.x+22*u,a.y+22*u},12*u,Canvas,16);
                        Icon(list,Glyph::Pin,{a.x+22*u,a.y+22*u},15*u,Amber);
                    }
                    ImGui::SetItemTooltip("%s",path.c_str());
                }
                if(hover && ImGui::IsMouseDoubleClicked(0) && !missing) m_Pending=Request{file,false};
                if(ImGui::BeginPopupContextItem("Actions"))
                {
                    if(ImGui::MenuItem("Open project",nullptr,false,!missing)) m_Pending=Request{file,false};
                    if(ImGui::MenuItem(row.pinned?"Unpin project":"Pin project")) pin=k;
                    if(ImGui::MenuItem("Copy path")) ImGui::SetClipboardText(path.c_str());
                    ImGui::Separator();
                    if(!m_OnlyPinned && ImGui::MenuItem(m_bLocalList?"Hide from list":"Remove from recent projects")) remove=k;
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            if(!n)
            {
                ImGui::Dummy({1,109*u});
                const auto p=ImGui::GetCursorScreenPos();
                Icon(list,m_OnlyPinned?Glyph::Pin:Glyph::FolderOpen,{p.x+space*.5f,p.y},49*u,PrimaryText);
                const auto text=projects.empty()?(m_OnlyPinned?"Pin a project to keep it here":"No recent projects"):
                    "No matching projects";
                const auto offset=ImGui::CalcTextSize(text).x*.5f;
                Text(list,{p.x+space*.5f-offset,p.y+47*u},18*u,Caption,text);
                if(m_Search[0])
                {
                    ImGui::SetCursorScreenPos({p.x+space*.5f-77*u,p.y+93*u});
                    if(Tool("clear",Glyph::Close,"Clear search",nullptr,Fill::Raised,154*u,34*u))
                    {m_Search.fill(0); m_RefreshRows=true;}
                }
                else if(!m_OnlyPinned)
                {
                    ImGui::SetCursorScreenPos({p.x+space*.5f-77*u,p.y+93*u});
                    if(Tool("add-project",Glyph::Add,"New project",nullptr,Fill::Primary,154*u,34*u)) setPage(true);
                }
            }
            if(pin>=0)
            {
                const auto file=projects[pin];
                if(auto status=SetPinned(file,!IsPinned(file));!status) m_Error=status.GetError();
                else if(m_OnlyPinned) m_File.fill(0);
            }
            else if(remove>=0)
            {
                if(ToUtf8(projects[remove])==m_File.data()) m_File.fill(0);
                projects.erase(projects.begin()+remove);
                m_RefreshRows=true;
                if(!m_bLocalList) SaveRecent();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();

            const auto selected=FromUtf8(m_File.data());
            label(start,y0+20,"Project details",25,Ink,true);
            if(!selected.empty() && selected.is_absolute() && selected.extension()==".antproject")
            {
                const auto pinned=IsPinned(selected);
                cursor(start+w-35,y0+18);
                if(Action("pin",pinned?Glyph::PinOff:Glyph::Pin,nullptr,pinned?"Unpin project":"Pin project",
                    pinned?Amber:Caption,pinned?Fill::Active:Fill::Raised,35*u,false,33*u))
                {
                    if(auto status=SetPinned(selected,!pinned);!status) m_Error=status.GetError();
                    else if(m_OnlyPinned && pinned) m_File.fill(0);
                }
                ImGuiTrace::TraceLastItem("Launcher","Project","Pin");
            }
            bool missing=false;
            const auto pictureAt=at(start,y0+69);
            if(!m_Previews || !m_Previews->DrawCover(selected,pictureAt,{w*u,177*u},true,&missing))
            {
                d.AddRectFilled(pictureAt,at(start+w,y0+246),Field,7*u);
                Icon(d,Glyph::Project,at(start+w/2,y0+157),40*u,Muted);
            }
            const auto name=selected.empty()?std::string("Choose a project"):ToUtf8(selected.stem());
            label(start,y0+264,name.c_str(),23,Ink,true,w);
            const auto* info=m_Previews && !selected.empty()?&m_Previews->m_Covers[Previews::Hero]:nullptr;
            const auto version=info && !info->version.empty()?"AntEngine  "+info->version:std::string("AntEngine");
            label(start,y0+305,missing?"Project file not found":version.c_str(),17,missing?Amber:Caption,true,w);
            if(info && !info->startup.empty())
            {
                Icon(d,Glyph::Scene,at(start+8,y0+348),16*u,Amber);
                label(start+24,y0+338,info->startup.c_str(),16,Muted,false,w-25);
            }
            d.AddLine(at(start,y0+375),at(start+w,y0+375),Border);
        }

        const auto locationY=m_bCreate?y0+191:y0+401;
        label(start,locationY,m_bCreate?"Location":"Project file",17,Caption,true);
        if(m_bCreate && (!m_Recent.empty() || !m_Pinned.empty() || !m_FolderLibrary.empty()))
        {
            cursor(start+w-96,locationY-4);
            if(Action("recent-path",Glyph::History,"Recent","Choose a parent from the project library",
                PrimaryText,Fill::Quiet,96*u,false,24*u)) ImGui::OpenPopup("Locations");
            if(ImGui::BeginPopup("Locations"))
            {
                std::vector<fs::path> folders;
                const auto add=[&](const fs::path& item){
                    if(item.empty() || std::ranges::find(folders,item)!=folders.end()) return;
                    folders.push_back(item);
                    const auto path=ToUtf8(item);
                    if(ImGui::Selectable(path.c_str(),path==m_Folder.data()) && path.size()<m_Folder.size())
                    {
                        std::memcpy(m_Folder.data(),path.c_str(),path.size()+1);
                        m_Error.clear();
                    }
                };
                add(m_FolderLibrary);
                for(const auto& project:m_Recent) add(project.parent_path().parent_path());
                for(const auto& project:m_Pinned) add(project.parent_path().parent_path());
                ImGui::EndPopup();
            }
        }
        cursor(start,locationY+26);
        auto& location=m_bCreate?m_Folder:m_File;
        ImGui::SetNextItemWidth((w-52)*u);
        enter|=ImGui::InputTextWithHint(m_bCreate?"##directory":"##file",
            m_bCreate?"Choose a parent folder":"Choose an .antproject file",location.data(),location.size(),
            ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_ElideLeft);
        if(ImGui::IsItemEdited()) m_Error.clear();
        if(location[0]) ImGui::SetItemTooltip("%s",location.data());
        cursor(start+w-43,locationY+26);
        if(Tool("browse",Glyph::FolderOpen,nullptr,"Choose a folder or project",Fill::Raised,43*u,38*u)) Browse(m_bCreate);

        const auto target=m_bCreate?NewProjectFile(FromUtf8(m_Folder.data()),m_Name.data()):FromUtf8(m_File.data());
        Destination check;
        if(location[0] && target.empty()) check.issue="Choose a valid project name.";
        else if(location[0] && !target.is_absolute()) check.issue="Enter a full path.";
        else if(location[0] && !m_bCreate && target.extension()!=".antproject") check.issue="Choose an .antproject file.";
        else if(location[0] && m_bCreate)
            check=m_Previews?m_Previews->Inspect(target):CheckDestination(target);

        const bool ready=!target.empty() && check.issue.empty() && !check.pending && !m_Pending;
        const auto path=m_bCreate?target:target.parent_path();
        const auto fullPath=ToUtf8(path);
        const auto detail=check.pending?std::string("Checking destination..."):!target.empty()?fullPath:
            m_bCreate?std::string("Choose a parent folder to continue."):std::string("Select a project or browse for a file.");
        const bool error=!m_Error.empty() || !check.issue.empty();
        const auto& message=!m_Error.empty()?m_Error:!check.issue.empty()?check.issue:detail;
        const float hint=end-115;
        d.AddLine(at(start,hint),at(start+w,hint),Border);
        Icon(d,error?Glyph::Bolt:Glyph::Folder,at(start+8,hint+22),15*u,error?Amber:Muted);
        const bool offer=m_Error.empty() && !check.suggestion.empty();
        const auto fit=w-(offer?166.f:26.f);
        auto shown=message;
        if(!error && !check.pending && !path.empty() &&
           ImGui::GetFont()->CalcTextSizeA(15.5f*u,FLT_MAX,0,shown.c_str()).x>fit*u)
        {
            shown="... / "+ToUtf8(path.parent_path().filename())+" / "+ToUtf8(path.filename());
            if(ImGui::GetFont()->CalcTextSizeA(15.5f*u,FLT_MAX,0,shown.c_str()).x>fit*u)
                shown="... / "+ToUtf8(path.filename());
        }
        label(start+24,hint+13,shown.c_str(),15.5f,error?Amber:Muted,false,fit);
        if(ImGui::IsMouseHoveringRect(at(start,hint),at(start+fit+24,hint+40))) ImGui::SetTooltip("%s",message.c_str());
        if(offer)
        {
            const auto suggestion="Use "+check.suggestion;
            cursor(start+w-135,hint+8);
            if(Action("unique",Glyph::Rename,check.suggestion.size()<=12?suggestion.c_str():"Use free name",
                suggestion.c_str(),PrimaryText,Fill::Active,135*u,false,29*u))
            {
                std::memcpy(m_Name.data(),check.suggestion.c_str(),check.suggestion.size()+1);
                m_Error.clear();
            }
            ImGuiTrace::TraceLastItem("Launcher","Destination","Suggest");
        }
        cursor(start,end-69);
        ImGui::BeginDisabled(!ready);
        if((Tool("accept",Glyph::Arrow,m_bCreate?"Create project":"Open selected project",nullptr,
            Fill::Primary,w*u,46*u) || enter) && ready && !m_Pending)
            m_Pending=Request{target,m_bCreate,m_Template,m_Workspace};
        ImGuiTrace::TraceLastItem("Launcher","Accept",m_bCreate?"Create":"Open");
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos({origin.x+width-1,origin.y+height-1});
        ImGui::Dummy({1,1});
        if(modal && m_Pending) ImGui::CloseCurrentPopup();
        ImGui::PopFont();
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(2);
        if(modal) ImGui::EndPopup();
        else ImGui::End();
    }
#else
    struct EditorProjectBrowser::Previews {};
    EditorThumbnails* EditorProjectBrowser::Thumbnails() noexcept { return nullptr; }
    void EditorProjectBrowser::DrawPicker(std::optional<bool>) {}
    void EditorProjectBrowser::ConfigureFonts(bool) {}
    void EditorProjectBrowser::PrepareInterface(const EditorAppearance&) {}
    Status EditorProjectBrowser::CheckInterfaceFrame() { return Status::Success(); }
    void EditorProjectBrowser::Draw(const Ant::DebugUI::DebugUIFrameContext&) {}
#endif

    EditorProjectBrowser::EditorProjectBrowser() = default;
    EditorProjectBrowser::~EditorProjectBrowser() = default;
}
