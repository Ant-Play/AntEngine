// Read-only diagnostics. Run outside the regular suite on isolated projects.
// --geometry hashes the cooked representation after decoding each source.
// --open measures registry construction, world publication and clean reopen.
#include "AntMeshLoader.h"
#include "IO/AtomicFileWriter.h"
#include "TextureAsset.h"
#include <array>
#include "Cryptography/Sha256.h"
#include "EditorContext.h"
#include "EditorPlacement.h"
#include "Actor.h"
#include "CameraComponent.h"
#include <cmath>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace
{
    namespace fs=std::filesystem;
    using Clock=std::chrono::steady_clock;
    double Elapsed(Clock::time_point from)
    {
        return std::chrono::duration<double,std::milli>(Clock::now()-from).count();
    }

    void Geometry(const fs::path& root,bool stream)
    {
        std::vector<fs::path> files;
        for(const auto& item:fs::recursive_directory_iterator(root))
            if(item.is_regular_file() && item.path().extension()==".antmesh") files.push_back(item.path());
        if(files.empty()) throw std::runtime_error("no meshes found");
        std::ranges::sort(files);
        std::cout<<"file\tbytes\tvertices\tindices\treadMs\tcookedSha256\n";
        for(const auto& file:files)
        {
            const auto path=file.lexically_relative(root).generic_u8string();
            const auto name=std::string(reinterpret_cast<const char*>(path.data()),path.size());
            const auto start=Clock::now();
            auto loaded=[&]{
                if(!stream) return Ant::Asset::LoadAntMesh(file);
                std::ifstream source(file,std::ios::binary);
                return Ant::Asset::LoadAntMesh(source);
            }();
            const auto duration=Elapsed(start);
            if(!loaded.IsValid()) throw std::runtime_error(name+" "+loaded.GetErrorMessage());
            const auto& asset=loaded.GetAsset();
            auto cooked=Ant::Asset::SaveCookedAntMesh(asset);
            if(!cooked) throw std::runtime_error(name+" "+cooked.GetError());
            const auto hash=Ant::ComputeSha256(std::as_bytes(std::span(cooked.GetValue())));
            std::cout<<name<<'\t'<<fs::file_size(file)<<'\t'<<asset.GetVertexCount()<<'\t'
                <<asset.GetIndexCount()<<'\t'<<duration<<'\t'<<std::hex;
            for(auto b:hash) std::cout<<std::setw(2)<<std::setfill('0')<<int(b);
            std::cout<<std::dec<<'\n'<<std::flush;
        }
    }

    void Textures(const fs::path& root)
    {
        using namespace Ant::Asset;
        std::vector<fs::path> files;
        for(const auto& item:fs::recursive_directory_iterator(root))
            if(item.is_regular_file() && item.path().extension()==".anttex") files.push_back(item.path());
        if(files.empty()) throw std::runtime_error("no textures found");
        std::ranges::sort(files);
        std::cout<<"file\tbytes\tlevels\twidth\theight\tfullMs\tpreviewMs\tpreviewBytes\n";
        for(const auto& file:files)
        {
            const auto path=file.lexically_relative(root).generic_u8string();
            const auto name=std::string(reinterpret_cast<const char*>(path.data()),path.size());
            const auto before=Clock::now();
            std::ifstream input(file,std::ios::binary);
            auto source=ReadAntTextureFile(input);
            if(!source) throw std::runtime_error(name+" "+source.GetError());
            const auto fullMs=Elapsed(before);
            const auto& asset=source.GetValue();
            const auto& mips=asset.GetMips();
            const auto* desired=&mips.front();
            for(const auto& mip:mips)
                if(std::max(mip.m_Width,mip.m_Height)>=144) desired=&mip;
            const auto start=Clock::now();
            std::ifstream opened(file,std::ios::binary);
            const auto preview=ReadAntTexturePreview(opened,144,8*1024*1024);
            const auto previewMs=Elapsed(start);
            if(!preview) throw std::runtime_error(name+" "+preview.GetError());
            const auto& thumb=preview.GetValue();
            if(thumb.GetMips().size()!=1 || thumb.GetFormat()!=asset.GetFormat() ||
                thumb.GetWidth()!=desired->m_Width || thumb.GetHeight()!=desired->m_Height ||
                thumb.GetRowPitchInBytes()!=desired->m_RowPitchInBytes || thumb.GetPixels()!=desired->m_Pixels)
                throw std::runtime_error(name+" unexpected thumbnail contents");
            const auto encoded=SaveAntTexture(asset);
            std::ifstream original(file,std::ios::binary);
            std::array<char,65536> block;
            for(std::size_t offset=0;offset<encoded.size();offset+=block.size())
            {
                const auto length=std::min(encoded.size()-offset,block.size());
                if(!original.read(block.data(),static_cast<std::streamsize>(length)) ||
                    !std::equal(block.begin(),block.begin()+length,encoded.begin()+offset))
                    throw std::runtime_error(name+" texture round trip differs");
            }
            if(original.peek()!=std::char_traits<char>::eof()) throw std::runtime_error(name+" extra bytes");
            std::cout<<name<<'\t'<<encoded.size()<<'\t'<<mips.size()<<'\t'<<asset.GetWidth()<<'\t'<<asset.GetHeight()<<'\t'
                <<fullMs<<'\t'<<previewMs<<'\t'<<thumb.GetPixels().size()<<'\n'<<std::flush;
        }
    }

    void Pick(const fs::path& project)
    {
        using namespace Ant::Editor;
        using namespace Ant::Math;
        EditorContext context;
        auto opened=context.OpenProject(project);
        if(!opened.IsValid()) throw std::runtime_error(opened.GetErrorMessage());
        auto status=context.GetDocument().OpenStartup();
        if(!status) throw std::runtime_error(status.GetError());
        const Ant::Scene::CameraComponent* camera=nullptr;
        context.GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor){
            if(!camera) camera=actor.GetComponent<Ant::Scene::CameraComponent>();
        });
        if(!camera) throw std::runtime_error("The active scene has no camera");
        const auto inverse=camera->BuildViewProjectionMatrix().Inverse();
        const auto revision=context.GetWorld().GetMutationRevision();
        std::cout<<"index\tms\tactor\tcomponent\tindexOffset\tmaterial\tdistance\tx\ty\tz\tnx\tny\tnz\n";
        std::cout<<std::setprecision(17);
        for(int n=0;n<1024;++n)
        {
            // A scrambled screen grid followed by a continuous brush path.
            const auto sample=(n*409+388)%768;
            const double x=n<768?((sample%32+.5)/16.-1.):.65*std::sin(.051*n);
            const double y=n<768?((sample/32+.5)/12.-1.):.23*std::cos(.092*n)-.24;
            const auto origin=inverse.TransformPoint({x,y,0});
            const Ray ray(origin,inverse.TransformPoint({x,y,1})-origin);
            const auto start=Clock::now();
            const auto hit=PickEditorSurface(context,ray,camera->GetFarClipPlane(),n%2!=0);
            const auto ms=Elapsed(start);
            const auto material=PickedMaterial(context,hit);
            const auto* owner=context.GetWorld().ResolveActor(hit.m_Actor);
            std::cout<<n<<'\t'<<ms<<'\t'<<(owner?owner->GetSceneObjectId().ToString():"-")<<'\t'
                <<(owner?hit.m_Component.ToString():"-")<<'\t'<<hit.m_FirstIndex<<'\t'
                <<(material.IsValid()?material.ToSerializedString():"-")<<'\t'
                <<hit.m_Distance<<'\t'<<hit.m_Point.X()<<'\t'<<hit.m_Point.Y()<<'\t'<<hit.m_Point.Z()<<'\t'
                <<hit.m_Normal.X()<<'\t'<<hit.m_Normal.Y()<<'\t'<<hit.m_Normal.Z()<<'\n';
            if(!(n%16)) std::cout.flush();
        }
        if(context.GetWorld().GetMutationRevision()!=revision || context.GetDocument().IsDirty())
            throw std::runtime_error("surface queries modified the level");
    }

    void Open(const fs::path& project)
    {
        using namespace Ant::Editor;
        EditorContext context;
        const auto start=Clock::now();
        auto result=context.OpenProject(project);
        if(!result.IsValid()) throw std::runtime_error(result.GetErrorMessage());
        std::cout<<"registry ms="<<Elapsed(start)<<" entries="<<context.GetAssetBrowserModel().GetEntries().size()<<'\n'<<std::flush;
        auto& doc=context.GetDocument();
        std::string scene;
        for(int step=0;step<3;++step)
        {
            const auto before=Clock::now();
            auto opened=step==0?doc.OpenStartup():doc.Reopen();
            if(!opened) throw std::runtime_error(opened.GetError());
            const auto ms=Elapsed(before);
            const auto t=doc.GetLastEditTiming();
            std::cout<<(step==0?"open":"reopen")<<" ms="<<ms<<" validationMs="<<t.m_ValidationMs
                <<" publicationMs="<<t.m_WorldPublicationMs<<" actors="<<context.GetWorld().GetActorCount()
                <<" assets="<<context.GetAssetManager().GetLoadedCount()<<'\n'<<std::flush;
            const auto content=doc.GetCanonicalScene();
            if(!content || doc.IsDirty() || (step && scene!=content.GetValue()))
                throw std::runtime_error("open was unstable");
            if (!step)
            {
                const auto& load = context.GetLastImportStats();
                std::cout << "decode workers=" << load.workers << " scheduled=" << load.scheduled
                    << " consumed=" << load.consumed << " bytes=" << load.sourceBytes
                    << " maxInput=" << load.peakWindowBytes << " waitMs=" << load.waitMs
                    << " scene=" << Ant::IO::AtomicFileWriter::ComputeFingerprint(content.GetValue()).ToHexString()
                    << '\n' << std::flush;
            }
            scene=content.GetValue();
        }
    }
}

int main(int argc,char** argv)
try
{
    if(argc!=3) throw std::runtime_error("Expected --pick <project>, --open <project>, --geometry <Content>, --textures <Content> or --stream <Content>");
    std::cout<<std::fixed<<std::setprecision(5);
    const std::string_view mode(argv[1]),path(argv[2]);
    const fs::path input(std::u8string_view(reinterpret_cast<const char8_t*>(path.data()),path.size()));
    if(mode=="--pick") Pick(input);
    else if(mode=="--open") Open(input);
    else if(mode=="--textures") Textures(input);
    else if(mode=="--stream" || mode=="--geometry") Geometry(input,mode=="--stream");
    else throw std::runtime_error("unknown profile mode");
    return 0;
}
catch(const std::exception& error)
{
    std::cerr<<"Open profile failed: "<<error.what()<<'\n';
    return 1;
}
