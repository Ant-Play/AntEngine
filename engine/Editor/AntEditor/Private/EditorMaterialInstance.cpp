#include "EditorContext.h"

#include "AssetSerializer.h"
#include "AssetMetadata.h"
#include "EditorProjectBrowser.h"
#include "ProjectPaths.h"
#include "IO/AtomicFileWriter.h"

namespace Ant::Editor
{
    Ant::Result<Ant::Asset::AssetReference,std::string> EditorContext::CreateMaterial(
        const std::filesystem::path& path,const Ant::Asset::AssetReference& parent)
    {
        using namespace Ant::Asset;
        using namespace Ant::IO;
        using namespace Ant::Serialization;
        namespace fs=std::filesystem;
        using Result=Ant::Result<AssetReference,std::string>;
        if(IsPlaying() || IsInspectingAsset() || m_Document.IsTransactionActive() ||
           m_ProjectContext.GetProjectFile().empty())
            return Result::Failure("Return to an editable project before creating a material");
        try
        {
            const auto target=Ant::Project::NormalizeProjectPath(
                path.is_absolute()?path:m_ProjectContext.GetProjectRoot()/path);
            const auto nameBytes=target.stem().u8string();
            const std::string name(nameBytes.begin(),nameBytes.end());
            if(target.extension()!=".antmat" ||
               EditorProjectBrowser::NewProjectFile(target.parent_path(),name).empty())
                return Result::Failure("Choose a valid .antmat filename");
            const auto logical=m_ProjectContext.MakeAssetPath(target);
            if(!logical.IsValid()) return Result::Failure(logical.GetErrorMessage());
            auto sidecar=target;
            sidecar.replace_extension(".antmeta");
            if(m_AssetRegistry.FindByPath(logical.m_Path) || fs::exists(target) || fs::exists(sidecar))
                return Result::Failure("An asset or metadata file already uses this name");
            const auto directory=fs::weakly_canonical(target.parent_path());
            bool inside=false;
            for(const auto& root:m_ProjectContext.GetContentRoots())
            {
                if(!Ant::Project::IsPathInsideDirectory(directory/target.filename(),fs::weakly_canonical(root.m_Path)))
                    continue;
                inside=true;
                break;
            }
            if(!inside) return Result::Failure("Material destination is outside the project's content roots");

            MaterialAssetDocument material;
            material.m_DebugName=name;
            material.m_BaseColor=Ant::Math::LinearColor(.55f,.55f,.55f,1);
            AssetData entry;
            entry.m_Type=AssetType::Material;
            entry.m_Id=AssetId::Persistent(Ant::Guid::NewGuid()).GetValue();
            entry.m_Path=logical.m_Path;
            entry.m_SourceFile=target;
            entry.m_DisplayName=name;
            entry.m_bHasPersistentMetadata=true;
            if(parent.IsValid())
            {
                const auto* source=parent.IsPersistent()?m_AssetRegistry.FindById(parent.GetId()):
                    m_AssetRegistry.FindByPath(parent.GetAssetPath());
                if(!source || source->m_Type!=AssetType::Material || !source->m_Id.IsPersistent() ||
                   (parent.GetAssetPath().IsValid() && parent.GetAssetPath()!=source->m_Path))
                    return Result::Failure("Choose a registered parent material with a persistent ID");
                material.m_Parent=AssetReference::FromIdAndPath(source->m_Id,source->m_Path,source->m_Type);
                const auto checked=m_AssetManager->Load(material.m_Parent);
                if(!checked.IsValid()) return Result::Failure(checked.GetErrorMessage());
                (void)m_AssetManager->Release(checked.m_Handle);
                entry.m_Dependencies.push_back(material.m_Parent);
            }
            const auto encoded=AssetSerializer::SaveMaterial(material);
            if(encoded.m_Diagnostics.HasErrors() || encoded.m_Text.empty())
                return Result::Failure("Could not serialize the new material");
            const auto bytes=std::as_bytes(std::span(encoded.m_Text));
            entry.m_MaterialSourceDigest=Ant::ComputeSha256(bytes);
            const auto reference=AssetReference::FromIdAndPath(entry.m_Id,entry.m_Path,entry.m_Type);
            const auto meta=AssetMetadataSerializer::SaveToText({
                .m_Id=entry.m_Id,.m_Type=entry.m_Type,.m_Dependencies=entry.m_Dependencies});
            if(meta.empty()) return Result::Failure("Could not serialize asset metadata");
            fs::create_directories(directory);
            // Stage both payloads and the compatible registry rebind before
            // publication. The material is installed last. Installation keeps
            // an exact-object rollback handle for just the new sidecar.
            auto stage=[](const fs::path& destination,std::string_view text) {
                return AtomicFileWriter::Prepare({.m_TargetPath=destination,.m_Content=text,
                    .m_Operation=AtomicFileOperation::InstallIfAbsent,
                    .m_Validator=[text](std::string_view read){
                        return text==read?Ant::Status::Success():Ant::Status::Failure("Asset readback differs");
                    }});
            };
            auto data=stage(target,encoded.m_Text);
            if(!data) return Result::Failure(data.GetError().m_Reason);
            auto metadata=stage(sidecar,meta);
            if(!metadata) return Result::Failure(metadata.GetError().m_Reason);
            auto candidate=m_AssetRegistry.PrepareAdditivePublication(std::move(entry),bytes);
            if(!candidate) return Result::Failure("Could not stage the new material for this project");
            auto rebind=m_AssetManager->PrepareCompatibleRebind(candidate.GetValue());
            if(!rebind) return Result::Failure(rebind.GetError().m_Message);
            auto permit=m_AssetManager->AcquirePreparedRebindCommitPermit(
                m_AssetRegistry,std::move(candidate.GetValue()),std::move(rebind.GetValue()));
            if(!permit.IsValid()) return Result::Failure("Content changed while preparing the material");
            auto info=AtomicFileWriter::Commit(std::move(metadata.GetValue()));
            if(!info.m_Result.IsCommitted()) return Result::Failure(info.m_Result.m_Reason);
            const auto committed=AtomicFileWriter::Commit(std::move(data.GetValue()));
            if(!committed.m_Result.IsCommitted())
            {
                if(committed.m_Result.m_Outcome==AtomicFileOutcome::Indeterminate ||
                   !info.m_InstalledObjectRemoval.IsValid() || !info.m_InstalledObjectRemoval.Execute().IsCommitted())
                    return Result::Failure("Material publication was interrupted. Inspect the destination and metadata before retrying.");
                return Result::Failure(committed.m_Result.m_Reason);
            }
            permit.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
            permit.m_Permit.CompleteAfterActivation();
            m_AssetManager->DrainDeferredRetiredReleases();
            m_AssetBrowserModel.RefreshFromRegistry();
            return Result::Success(reference);
        }
        catch(const std::exception& error) {return Result::Failure(error.what());}
    }

    Ant::Result<std::string, std::string> EditorContext::EditMaterialInstance(
        const Ant::Asset::AssetReference& material, std::string_view name,
        std::optional<std::string_view> value, std::string_view expectedFingerprint)
    {
        return CommitMaterialEdit(material,expectedFingerprint,[&](auto& document){
            return Ant::Serialization::AssetSerializer::EditMaterialOverride(document,name,value);
        });
    }

    Ant::Result<std::string,std::string> EditorContext::CommitMaterialEdit(
        const Ant::Asset::AssetReference& material,std::string_view expectedFingerprint,const MaterialEdit& change)
    {
        using namespace Ant::Asset;
        using namespace Ant::IO;
        using namespace Ant::Serialization;
        using Result = Ant::Result<std::string, std::string>;
        if (IsPlaying() || m_Document.IsTransactionActive())
            return Result::Failure("material editing requires the editor outside play and scene transactions");
        const auto* entry = material.IsPersistent() ? m_AssetRegistry.FindById(material.GetId())
                                                      : m_AssetRegistry.FindByPath(material.GetAssetPath());
        if (!entry || entry->m_Type != AssetType::Material || entry->m_bPackageEntry ||
            (material.GetAssetPath().IsValid() && material.GetAssetPath() != entry->m_Path) ||
            entry->m_Tags.contains("AntImportPayloadSHA256"))
            return Result::Failure("the reference must resolve to an editable project material");
        const auto file = entry->m_SourceFile;
        const auto read = ReadAssetSourceFile(file);
        if (!read)
            return Result::Failure(read.GetError());
        const auto fingerprint = AtomicFileWriter::ComputeFingerprint(read.GetValue());
        if (Ant::ComputeSha256(std::as_bytes(std::span(read.GetValue()))) != entry->m_MaterialSourceDigest ||
            (!expectedFingerprint.empty() && fingerprint.ToHexString() != expectedFingerprint))
            return Result::Failure("material changed on disk; rescan the project first");
        auto loaded = AssetSerializer::LoadMaterial(read.GetValue(), file.string());
        if (loaded.m_Diagnostics.HasErrors())
            return Result::Failure(loaded.m_Diagnostics.GetRecords().front().m_Message);
        const auto edit = change(loaded.m_Document);
        if (!edit)
            return Result::Failure(edit.GetError());
        const auto saved = AssetSerializer::SaveMaterial(loaded.m_Document);
        if (saved.m_Diagnostics.HasErrors() || saved.m_Text.empty())
            return Result::Failure("could not encode the edited material");

        auto lease = m_AssetManager->Load(material);
        if (!lease.IsValid())
            return Result::Failure(lease.GetErrorMessage());
        struct ReleaseMaterial
        {
            AssetManager& m_Manager;
            AssetHandle m_Handle;
            ~ReleaseMaterial() { (void)m_Manager.Release(m_Handle); }
        } release{*m_AssetManager, lease.m_Handle};
        const auto candidateBytes = std::as_bytes(std::span(saved.m_Text));
        const auto previous=m_AssetRegistry.GetRevision();
        auto candidate = m_AssetRegistry.PrepareMaterialContentUpdate(material, candidateBytes);
        if (!candidate)
            return Result::Failure("could not prepare the material dependency update");
        const auto published=candidate.GetValue().GetPublishedRevision();
        auto refreshed = m_AssetManager->PrepareCompatibleRebind(candidate.GetValue(), {.m_bRefreshImportedAssets = true});
        if (!refreshed)
            return Result::Failure(refreshed.GetError().m_Message);

        AtomicFileRequest request;
        request.m_TargetPath = file;
        request.m_Content = saved.m_Text;
        request.m_Operation = AtomicFileOperation::ReplaceExisting;
        request.m_Validator = [&saved](std::string_view bytes) {
            return bytes == saved.m_Text ? Ant::Status::Success() :
                Ant::Status::Failure("material readback disagrees with the validated definition");
        };
        auto write = AtomicFileWriter::Prepare(request);
        if (!write)
            return Result::Failure(write.GetError().m_Reason);
        if (write.GetValue().GetEvidence().m_Baseline.m_Content != fingerprint)
            return Result::Failure("material changed before save");
        auto permit = m_AssetManager->AcquirePreparedRebindCommitPermit(
            m_AssetRegistry, std::move(candidate.GetValue()), std::move(refreshed.GetValue()));
        if (!permit.IsValid())
            return Result::Failure("material changed during preparation");
        const auto committed = AtomicFileWriter::Commit(std::move(write.GetValue()));
        if (!committed.m_Result.IsCommitted())
            return Result::Failure(committed.m_Result.m_Reason);
        permit.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
        permit.m_Permit.CompleteAfterActivation();
        m_AssetManager->DrainDeferredRetiredReleases();
        m_Document.OnMaterialRebind(previous,published);
        m_AssetBrowserModel.RefreshFromRegistry();
        return Result::Success(AtomicFileWriter::ComputeFingerprint(saved.m_Text).ToHexString());
    }
}
