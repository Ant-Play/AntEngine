#include "EditorContext.h"

#include "AssetSerializer.h"
#include "IO/AtomicFileWriter.h"

namespace Ant::Editor
{
    Ant::Result<std::string, std::string> EditorContext::EditMaterialInstance(
        const Ant::Asset::AssetReference& material, std::string_view name,
        std::optional<std::string_view> value, std::string_view expectedFingerprint)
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
            return Result::Failure("the reference must resolve to an editable project's material instance");
        const auto file = entry->m_SourceFile;
        const auto read = ReadAssetSourceFile(file);
        if (!read)
            return Result::Failure(read.GetError());
        const auto fingerprint = AtomicFileWriter::ComputeFingerprint(read.GetValue());
        if (Ant::ComputeSha256(std::as_bytes(std::span(read.GetValue()))) != entry->m_MaterialSourceDigest ||
            (!expectedFingerprint.empty() && fingerprint.ToHexString() != expectedFingerprint))
            return Result::Failure("material instance changed on disk; rescan the project first");
        auto loaded = AssetSerializer::LoadMaterial(read.GetValue(), file.string());
        if (loaded.m_Diagnostics.HasErrors())
            return Result::Failure(loaded.m_Diagnostics.GetRecords().front().m_Message);
        const auto edit = AssetSerializer::EditMaterialOverride(loaded.m_Document, name, value);
        if (!edit)
            return Result::Failure(edit.GetError());
        const auto saved = AssetSerializer::SaveMaterial(loaded.m_Document);
        if (saved.m_Diagnostics.HasErrors() || saved.m_Text.empty())
            return Result::Failure("could not encode the edited material instance");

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
        auto candidate = m_AssetRegistry.PrepareMaterialContentUpdate(material, candidateBytes);
        if (!candidate)
            return Result::Failure("could not prepare the material instance dependency update");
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
            return Result::Failure("material instance changed before save");
        auto permit = m_AssetManager->AcquirePreparedRebindCommitPermit(
            m_AssetRegistry, std::move(candidate.GetValue()), std::move(refreshed.GetValue()));
        if (!permit.IsValid())
            return Result::Failure("material instance changed during preparation");
        const auto committed = AtomicFileWriter::Commit(std::move(write.GetValue()));
        if (!committed.m_Result.IsCommitted())
            return Result::Failure(committed.m_Result.m_Reason);
        permit.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
        permit.m_Permit.CompleteAfterActivation();
        m_AssetManager->DrainDeferredRetiredReleases();
        m_AssetBrowserModel.RefreshFromRegistry();
        return Result::Success(AtomicFileWriter::ComputeFingerprint(saved.m_Text).ToHexString());
    }
}
