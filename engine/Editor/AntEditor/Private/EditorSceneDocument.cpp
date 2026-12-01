#include "EditorSceneDocumentImpl.h"

#include "Actor.h"
#include "AssetMetadata.h"
#include "ProjectPaths.h"
#include "SceneAssetServices.h"
#include "SceneComponent.h"

#include <algorithm>
#include <fstream>

namespace Ant::Editor
{
    using namespace Ant::Serialization;
    using Ant::IO::AtomicFileWriter;
    using Ant::Scene::SceneObjectId;
    namespace fs = std::filesystem;

    namespace
    {
        using TextResult = Ant::Result<std::string, std::string>;
        TextResult ReadSceneText(const fs::path& path)
        {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in)
                return TextResult::Failure("could not open scene file: " + path.string());
            const std::streamoff size = in.tellg();
            std::string text;
            if (size < 0 || static_cast<std::uintmax_t>(size) > text.max_size())
                return TextResult::Failure(
                    "scene length is unavailable or cannot be represented: " + path.string());
            text.resize(static_cast<std::size_t>(size));
            in.seekg(0);
            if (!in.read(text.data(), size) || in.peek() != std::char_traits<char>::eof() ||
                in.bad())
                return TextResult::Failure("scene file changed or could not be read completely: " +
                                           path.string());
            return TextResult::Success(std::move(text));
        }

        Ant::IO::AtomicFilePrepareResult PrepareWrite(const fs::path& target,
                                                      std::string_view bytes, bool install)
        {
            Ant::IO::AtomicFileRequest request;
            request.m_TargetPath = target;
            request.m_Content = bytes;
            request.m_Operation = install ? Ant::IO::AtomicFileOperation::InstallIfAbsent
                                          : Ant::IO::AtomicFileOperation::ReplaceExisting;
            request.m_Validator = [bytes](std::string_view readback) {
                return bytes == readback
                           ? Ant::Status::Success()
                           : Ant::Status::Failure(
                                 "scene readback differs from the validated document");
            };
            return AtomicFileWriter::Prepare(request);
        }
    } // namespace

    EditorSceneDocument::EditorSceneDocument(EditorContext& context)
        : m_Impl(Ant::MakeUnique<Impl>(context))
    {
    }
    EditorSceneDocument::~EditorSceneDocument() = default;
    bool EditorSceneDocument::IsOpen() const noexcept
    {
        return !m_Impl->m_SceneId.IsZero();
    }

    Ant::Result<Ant::UniquePtr<Ant::Scene::World>, std::string> EditorSceneDocument::CreatePlayWorld()
    {
        using Result = Ant::Result<Ant::UniquePtr<Ant::Scene::World>, std::string>;
        if (IsTransactionActive())
            return Result::Failure("finish the active document transaction before Play");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return Result::Failure(synced.GetError());
        auto authored = ValidateSceneDocument(Impl::Document(*m_Impl->Snapshot()), m_Impl->Services());
        if (!authored)
            return Result::Failure(DescribeSceneFailure(authored.GetError()));
        auto world = Ant::MakeUnique<Ant::Scene::World>();
        world->SetTypeRegistry(m_Impl->Services().m_TypeRegistry);
        if (!world->SetActorTypeCatalog(m_Impl->Services().m_ActorTypeCatalog))
            return Result::Failure("could not configure the Play world");
        auto staged = PrepareSceneInWorld(std::move(authored.GetValue()), m_Impl->Services(),
            m_Impl->m_Ledger.GetDependencies(), *world);
        if (!staged)
            return Result::Failure(staged.GetError());
        const auto published = world->CommitPreparedReplacement(std::move(staged.GetValue()));
        if (!published.m_bPublished)
            return Result::Failure("could not publish the Play world");
        return Result::Success(std::move(world));
    }
    bool EditorSceneDocument::IsDirty() const
    {
        return m_Impl->Dirty();
    }
    bool EditorSceneDocument::CanUndo() const noexcept
    {
        return !m_Impl->m_Group && m_Impl->m_Cursor != 0;
    }
    bool EditorSceneDocument::CanRedo() const noexcept
    {
        return !m_Impl->m_Group && m_Impl->m_Cursor < m_Impl->m_History.size();
    }
    const fs::path& EditorSceneDocument::GetPath() const noexcept
    {
        return m_Impl->m_Path;
    }
    Ant::Guid EditorSceneDocument::GetSceneId() const noexcept
    {
        return m_Impl->m_SceneId;
    }
    EditorEditTiming EditorSceneDocument::GetLastEditTiming() const noexcept { return m_Impl->m_Timing; }
    std::size_t EditorSceneDocument::GetHistoryBytes() const noexcept { return m_Impl->m_HistoryBytes; }

    Ant::Result<std::string, std::string> EditorSceneDocument::GetCanonicalScene()
    {
        using Result = Ant::Result<std::string, std::string>;
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return Result::Failure(synced.GetError());
        const auto image = m_Impl->EnsureImage();
        return image ? Result::Success(m_Impl->m_Image) : Result::Failure(image.GetError());
    }

    std::string EditorSceneDocument::GetOpenedDiskFingerprint() const
    {
        return m_Impl->m_DiskDigest ? m_Impl->m_DiskDigest->ToHexString() : "missing";
    }
    SceneObjectId EditorSceneDocument::GetSelectedActorId() const noexcept
    {
        return m_Impl->Selection();
    }

    Ant::Status EditorSceneDocument::SelectActor(SceneObjectId id)
    {
        if (id.IsValid() &&
            !m_Impl->m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).IsResolved())
            return Ant::Status::Failure("selected Actor was not found in the document");
        m_Impl->RestoreSelection(id);
        return Ant::Status::Success();
    }

    void EditorSceneDocument::Impl::Reset()
    {
        m_Context.GetAssetManager().RetireLedgerForTeardown(std::move(m_Ledger));
        m_Context.GetAssetManager().DrainDeferredRetiredReleases();
        m_SceneId = {};
        m_Path.clear();
        m_Image.clear();
        m_Snapshot.Reset();
        m_Working.reset();
        m_Index.reset();
        m_ImageInvalid = false;
        m_CleanDigest.reset();
        m_DiskDigest.reset();
        m_DiskRegistryRevision = 0;
        m_StorageUncertain = false;
        m_RecoveryOperation = {};
        m_Group.reset();
        m_RecoveryFile = {};
        m_RestoredFile = {};
        ClearHistory();
    }

    void EditorSceneDocument::ResetForProject()
    {
        m_Impl->Reset();
    }

    Ant::Result<Ant::Asset::AssetData, std::string> EditorSceneDocument::Impl::Locate(
        const fs::path& input) const
    {
        using namespace Ant::Asset;
        using Result = Ant::Result<AssetData, std::string>;
        const auto& project = m_Context.GetProjectContext();
        if (project.GetProjectFile().empty())
            return Result::Failure("open an engine project first");
        if (input.empty() || InferAssetTypeFromExtension(input) != AssetType::Scene)
            return Result::Failure("scene path must end in .antscene");
        const auto file = Ant::Project::NormalizeProjectPath(
            input.is_absolute() ? input : project.GetProjectRoot() / input);
        const auto logical = project.MakeAssetPath(file);
        if (!logical.IsValid())
            return Result::Failure(logical.GetErrorMessage());
        if (const auto* existing = m_Context.GetAssetRegistry().FindByPath(logical.m_Path))
            return Result::Success(*existing);
        AssetData data;
        data.m_Path = logical.m_Path;
        data.m_Type = AssetType::Scene;
        data.m_SourceFile = file;
        data.m_DisplayName = file.stem().string();
        return Result::Success(std::move(data));
    }

    Ant::Status EditorSceneDocument::Impl::Install(Validated&& document, SceneAssetPublication mode,
                                                   const Ant::Asset::AssetData* asset,
                                                   std::string_view source, fs::path path,
                                                   bool recovery, bool reuseDependencies)
    {
        const auto prefabs = ValidatePrefabAssets(document.GetDocument());
        if (!prefabs)
            return prefabs;
        const auto sceneId = document.GetDocument().m_SceneId;
        auto selection = sceneId == m_SceneId ? Selection() : Id{};
        const auto& actors = document.GetDocument().m_Actors;
        if (std::none_of(actors.begin(), actors.end(),
                         [&](const auto& actor) { return actor.m_Id == selection; }))
            selection = actors.empty() ? Id{} : actors.front().m_Id;
        auto canonical = WriteSceneDocument(document);
        if (!canonical)
            return Ant::Status::Failure(DescribeSceneFailure(canonical.GetError()));
        auto& image = canonical.GetValue();
        auto snapshot = document.GetDocumentSnapshot();
        const auto bytes = source.empty() ? std::string_view(image) : source;
        std::uint64_t worldRevision;
        if (reuseDependencies)
        {
            auto& world = m_Context.GetWorld();
            auto prepared = PrepareSceneInWorld(std::move(document), Services(), m_Ledger.GetDependencies(), world);
            if (!prepared)
                return Ant::Status::Failure(prepared.GetError());
            const auto published = world.CommitPreparedReplacement(std::move(prepared.GetValue()));
            if (!published.m_bPublished)
                return Ant::Status::Failure("the reopened scene could not replace the live World");
            worldRevision = published.m_bAuthoredMutationDuringActivation ? 0 : published.m_PublishedMutationRevision;
        }
        else
        {
            auto pending = SceneDocumentPublication::Prepare(m_Context, m_Ledger, std::move(document),
                                                             bytes, mode, asset, true);
            if (!pending)
                return Ant::Status::Failure(pending.GetError());
            const auto published = pending.GetValue().Publish();
            if (!published)
                return published;
            worldRevision = pending.GetValue().GetAuthoredRevision();
        }
        m_Context.ReleaseWorldAssetAcquisitions();
        m_SceneId = sceneId;
        m_Path.swap(path);
        AcceptImage(image, std::move(snapshot));
        m_ContentVersion = m_CleanVersion = ++m_NextContentVersion;
        m_CleanDigest = recovery ? std::nullopt : std::optional(m_ImageDigest);
        m_DiskDigest = m_Path.empty() ? std::nullopt
                                      : std::optional(AtomicFileWriter::ComputeFingerprint(source));
        m_DiskRegistryRevision = m_Context.GetAssetRegistry().GetRevision();
        m_StorageUncertain = false;
        m_WorldRevision = worldRevision;
        ClearHistory();
        RestoreSelection(selection);
        if (!recovery)
            RetireOwnRecovery();
        m_Context.GetAssetBrowserModel().RefreshFromRegistry();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::New(bool discard)
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction first");
        if (!discard && IsDirty())
            return Ant::Status::Failure("the current scene has unsaved changes");
        SceneDocument draft;
        draft.m_SceneId = Ant::Guid::NewGuid();
        auto validated = ValidateSceneDocument(std::move(draft), m_Impl->Services());
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        return m_Impl->Install(std::move(validated.GetValue()), SceneAssetPublication::InMemory,
                               nullptr, {}, {}, false);
    }

    Ant::Status EditorSceneDocument::Open(const fs::path& input, bool discard)
    {
        m_Impl->m_Timing = {};
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction first");
        if (!discard && IsDirty())
            return Ant::Status::Failure("the current scene has unsaved changes");
        auto located = m_Impl->Locate(input);
        if (!located)
            return Ant::Status::Failure(located.GetError());
        auto& asset = located.GetValue();
        auto bytes = ReadSceneText(asset.m_SourceFile);
        if (!bytes)
            return Ant::Status::Failure(bytes.GetError());
        const bool registered =
            m_Impl->m_Context.GetAssetRegistry().FindByPath(asset.m_Path) != nullptr;
        if (!registered)
        {
            auto metadataPath = asset.m_SourceFile;
            metadataPath.replace_extension(".antmeta");
            std::error_code error;
            if (fs::exists(metadataPath, error))
            {
                auto meta = Ant::Asset::AssetMetadataSerializer::LoadFromFile(metadataPath);
                if (!meta.IsValid() || meta.m_Metadata.m_Type != Ant::Asset::AssetType::Scene)
                    return Ant::Status::Failure("scene metadata is invalid: " +
                                                metadataPath.string());
                asset.m_Id = meta.m_Metadata.m_Id;
                asset.m_bHasPersistentMetadata = true;
                asset.m_Tags = std::move(meta.m_Metadata.m_Tags);
            }
            if (error)
                return Ant::Status::Failure(error.message());
        }
        const auto& context = m_Impl->m_Context;
        const auto* ledgerRoot = m_Impl->m_Ledger.GetScene();
        const bool reuseDependencies = registered && asset.m_SourceFile == m_Impl->m_Path &&
            !m_Impl->m_ImageInvalid && m_Impl->m_CleanDigest && m_Impl->m_ImageDigest == *m_Impl->m_CleanDigest &&
            !m_Impl->m_StorageUncertain && m_Impl->m_WorldRevision == context.GetWorld().GetMutationRevision() &&
            m_Impl->m_DiskRegistryRevision == context.GetAssetRegistry().GetRevision() && ledgerRoot &&
            ledgerRoot->m_Reference.GetId() == asset.m_Id && context.GetAssetManager().IsLoaded(ledgerRoot->m_Handle) &&
            m_Impl->m_DiskDigest && AtomicFileWriter::ComputeFingerprint(bytes.GetValue()) == *m_Impl->m_DiskDigest &&
            std::ranges::all_of(m_Impl->m_Ledger.GetDependencies(), [&](const auto& dependency) {
                return context.GetAssetManager().IsLoaded(dependency.m_Handle);
            });
        auto validated = [&] {
            Impl::EditTimer timer(m_Impl->m_Timing.m_ValidationMs);
            if (reuseDependencies)
            {
                // The source bytes and Registry have already been validated at the savepoint.
                // Reopen still builds a new World and resets its selection and history.
                return ValidateSceneDocument(Impl::Document(*m_Impl->Snapshot()), m_Impl->Services());
            }
            return PrepareSceneAssetDocument(SceneBytes(bytes.GetValue()), asset.m_Id,
                m_Impl->Services(), asset.m_SourceFile.string());
        }();
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        if (!asset.m_Id.IsPersistent())
            asset.m_Id =
                Ant::Asset::AssetId::Persistent(validated.GetValue().GetDocument().m_SceneId)
                    .GetValue();
        Impl::EditTimer timer(m_Impl->m_Timing.m_WorldPublicationMs);
        return m_Impl->Install(std::move(validated.GetValue()),
                               registered ? SceneAssetPublication::ExistingFile
                                          : SceneAssetPublication::NewFile,
                               &asset, bytes.GetValue(), asset.m_SourceFile, false, reuseDependencies);
    }

    Ant::Status EditorSceneDocument::OpenStartup(bool discard)
    {
        const auto& project = m_Impl->m_Context.GetProjectContext();
        if (project.GetProjectFile().empty())
            return Ant::Status::Failure("no project is open");
        const auto& reference = project.GetDescriptor().m_StartupScene;
        if (!reference.IsValid())
            return New(discard);
        const auto resolved = project.ResolveAssetPath(reference.GetAssetPath());
        if (!resolved.IsValid())
            return Ant::Status::Failure(resolved.GetErrorMessage());
        return Open(resolved.m_Path, discard);
    }

    Ant::Status EditorSceneDocument::Reopen(bool discard)
    {
        if (m_Impl->m_Path.empty())
            return Ant::Status::Failure("the scene has no saved path");
        return Open(m_Impl->m_Path, discard);
    }

    Ant::Status EditorSceneDocument::Impl::Store(const fs::path& input, bool saveAs)
    {
        m_Timing = {};
        EditTimer timer(m_Timing.m_SaveMs);
        if (m_Group)
            return Ant::Status::Failure("finish the active transaction before saving");
        if (input.empty())
            return Ant::Status::Failure("choose a .antscene path with Save As first");
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        auto located = Locate(input);
        if (!located)
            return Ant::Status::Failure(located.GetError());
        auto& asset = located.GetValue();
        const bool same = !m_Path.empty() && asset.m_SourceFile == m_Path;
        const bool install = saveAs && !same;
        const bool fork = install && (!m_Path.empty() || !m_CleanDigest);
        if (m_StorageUncertain && !install)
            return Ant::Status::Failure(
                "the previous save outcome is uncertain; reopen the file or save a copy");
        if (install)
        {
            std::error_code error;
            auto sidecar = asset.m_SourceFile;
            sidecar.replace_extension(".antmeta");
            if (m_Context.GetAssetRegistry().FindByPath(asset.m_Path) || fs::exists(sidecar, error))
                return Ant::Status::Failure(
                    "the Save As destination or its metadata already exists");
            if (error)
                return Ant::Status::Failure(error.message());
        }

        Document draft;
        {
            EditTimer copyTimer(m_Timing.m_DocumentCopyMs);
            draft = *Snapshot();
        }
        auto selection = Selection();
        if (fork)
            SceneEdits::Fork(draft, selection);
        auto validated = [&] {
            EditTimer validator(m_Timing.m_ValidationMs);
            return ValidateSceneDocument(std::move(draft), Services());
        }();
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        auto snapshot = validated.GetValue().GetDocumentSnapshot();
        const auto prefabs = ValidatePrefabAssets(*snapshot);
        if (!prefabs)
            return prefabs;
        const auto sceneId = validated.GetValue().GetDocument().m_SceneId;
        if (install)
            asset.m_Id = Ant::Asset::AssetId::Persistent(sceneId).GetValue();
        auto encoded = WriteSceneDocument(validated.GetValue());
        if (!encoded)
            return Ant::Status::Failure(DescribeSceneFailure(encoded.GetError()));
        auto& bytes = encoded.GetValue();
        auto disk = PrepareWrite(asset.m_SourceFile, bytes, install);
        if (!disk)
            return Ant::Status::Failure(disk.GetError().m_Reason);
        if (!install &&
            (!m_DiskDigest || disk.GetValue().GetEvidence().m_Baseline.m_Content != *m_DiskDigest))
            return Ant::Status::Failure(
                "scene changed on disk since it was opened; reopen or save a copy");
        auto pending = SceneDocumentPublication::Prepare(
            m_Context, m_Ledger, std::move(validated.GetValue()), bytes,
            install ? SceneAssetPublication::NewFile : SceneAssetPublication::ExistingFile, &asset,
            fork);
        if (!pending)
            return Ant::Status::Failure(pending.GetError());
        const auto committed = AtomicFileWriter::Commit(std::move(disk.GetValue()));
        if (!committed.m_Result.IsCommitted())
        {
            m_StorageUncertain |=
                committed.m_Result.m_Outcome == Ant::IO::AtomicFileOutcome::Indeterminate;
            return Ant::Status::Failure(committed.m_Result.m_Reason + " (" +
                                        asset.m_SourceFile.string() + ")");
        }
        auto published = pending.GetValue().Publish();
        if (!published)
        {
            m_StorageUncertain = true;
            return Ant::Status::Failure("scene was written but could not be published; reopen " +
                                        asset.m_SourceFile.string());
        }
        m_SceneId = sceneId;
        m_Path.swap(asset.m_SourceFile);
        AcceptImage(bytes, std::move(snapshot));
        m_DiskDigest = m_CleanDigest = m_ImageDigest;
        m_DiskRegistryRevision = m_Context.GetAssetRegistry().GetRevision();
        m_CleanVersion = m_ContentVersion;
        m_StorageUncertain = false;
        m_WorldRevision = pending.GetValue().GetAuthoredRevision();
        if (fork)
            ClearHistory();
        RestoreSelection(selection);
        RetireOwnRecovery();
        m_Context.GetAssetBrowserModel().RefreshFromRegistry();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Save()
    {
        return m_Impl->Store(m_Impl->m_Path, false);
    }
    Ant::Status EditorSceneDocument::SaveAs(const fs::path& path)
    {
        return m_Impl->Store(path, true);
    }
    Ant::Status EditorSceneDocument::Undo()
    {
        return m_Impl->Replay(false);
    }

    fs::path EditorSceneDocument::Impl::RecoveryPath() const
    {
        const auto& project = m_Context.GetProjectContext();
        if (project.GetProjectFile().empty())
            return {};
        const auto directory = project.GetProjectRoot() / "Saved" / "Recovery";
        if (!Ant::Project::IsPathInsideDirectory(directory, project.GetProjectRoot()))
            return {};
        return directory / ("AntEditor-" + m_SessionId.ToString() + ".antscene");
    }

    fs::path EditorSceneDocument::Impl::LatestRecovery() const
    {
        const auto slot = RecoveryPath();
        if (slot.empty())
            return {};
        std::error_code error;
        fs::path newest;
        fs::file_time_type stamp = fs::file_time_type::min();
        for (auto it = fs::directory_iterator(slot.parent_path(), error);
             !error && it != fs::directory_iterator(); it.increment(error))
        {
            const auto& item = *it;
            const auto& path = item.path();
            if (path.extension() != ".antscene" ||
                !path.filename().string().starts_with("AntEditor-"))
                continue;
            const auto status = item.symlink_status(error);
            if (error || !fs::is_regular_file(status))
                continue;
            const auto time = item.last_write_time(error);
            if (!error && (time > stamp || (time == stamp && path > newest)))
            {
                stamp = time;
                newest = path;
            }
        }
        return newest;
    }

    bool EditorSceneDocument::HasRecoverySnapshot() const
    {
        return !m_Impl->LatestRecovery().empty();
    }

    void EditorSceneDocument::DiscardOwnRecovery() noexcept
    {
        m_Impl->RetireOwnRecovery();
    }

    void EditorSceneDocument::Impl::RetireOwnRecovery() noexcept
    {
        auto retire = [](Ant::IO::FileSnapshotEvidence& evidence, Ant::Guid operation) noexcept {
            if (!evidence.m_bPresent)
                return;
            try
            {
                Ant::IO::AtomicPathAuthorizationRequest request;
                request.m_Path = evidence.m_CanonicalPath;
                request.m_Purpose = Ant::IO::AtomicPathPurpose::ExactObjectRemoval;
                request.m_Context = &evidence;
                request.m_Authorize =
                    [](void* user, const Ant::IO::AtomicPathAuthorizationView& view) noexcept {
                        const auto& expected = *static_cast<Ant::IO::FileSnapshotEvidence*>(user);
                        return view.m_File == expected.m_File &&
                               view.m_CanonicalPath == expected.m_CanonicalPath;
                    };
                auto path = AtomicFileWriter::AuthorizePath(request);
                if (path)
                {
                    auto removal = AtomicFileWriter::PrepareExactObjectRemoval(
                        std::move(path.GetValue()), operation, evidence.m_File, evidence.m_Content);
                    if (removal)
                        (void)removal.GetValue().Execute();
                }
            }
            catch (const std::exception&)
            {
                // A cleanup failure leaves an individually recoverable snapshot.
            }
            evidence = {};
        };
        retire(m_RecoveryFile, m_RecoveryOperation);
        retire(m_RestoredFile, m_SessionId);
    }

    Ant::Status EditorSceneDocument::WriteRecovery()
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction before writing recovery");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        const auto image = m_Impl->EnsureImage();
        if (!image)
            return image;
        const auto path = m_Impl->RecoveryPath();
        if (path.empty())
            return Ant::Status::Failure("no project recovery directory is available");
        std::error_code error;
        fs::create_directories(path.parent_path(), error);
        if (error)
            return Ant::Status::Failure(error.message());
        const bool exists = fs::exists(path, error);
        if (error)
            return Ant::Status::Failure(error.message());
        auto file = PrepareWrite(path, m_Impl->m_Image, !exists);
        if (!file)
            return Ant::Status::Failure(file.GetError().m_Reason);
        if (exists &&
            (!m_Impl->m_RecoveryFile.m_bPresent ||
             file.GetValue().GetEvidence().m_Baseline.m_File != m_Impl->m_RecoveryFile.m_File ||
             file.GetValue().GetEvidence().m_Baseline.m_Content !=
                 m_Impl->m_RecoveryFile.m_Content))
            return Ant::Status::Failure("recovery snapshot changed outside this session");
        auto committed = AtomicFileWriter::Commit(std::move(file.GetValue()));
        if (!committed.m_Result.IsCommitted())
            return Ant::Status::Failure(committed.m_Result.m_Reason);
        m_Impl->m_RecoveryOperation = committed.m_Result.m_Evidence.m_OperationId;
        m_Impl->m_RecoveryFile = std::move(committed.m_Result.m_Evidence.m_ObservedTarget);
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Recover(bool discard)
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction first");
        if (!discard && IsDirty())
            return Ant::Status::Failure("the current scene has unsaved changes");
        auto path = m_Impl->LatestRecovery();
        if (path.empty())
            return Ant::Status::Failure("no recovery snapshot was found");
        Ant::IO::AtomicPathAuthorizationRequest inspection;
        inspection.m_Path = path;
        inspection.m_Purpose = Ant::IO::AtomicPathPurpose::ExactObjectRemoval;
        inspection.m_Context = &path;
        inspection.m_Authorize = [](void* supplied,
                                    const Ant::IO::AtomicPathAuthorizationView& view) noexcept {
            return view.m_bRegularFile && !view.m_bReparsePoint &&
                   view.m_CanonicalPath == *static_cast<const fs::path*>(supplied);
        };
        auto observed = AtomicFileWriter::AuthorizePath(inspection);
        if (!observed)
            return Ant::Status::Failure(observed.GetError().m_Reason);
        Ant::IO::FileSnapshotEvidence snapshot;
        snapshot.m_bPresent = true;
        snapshot.m_File = observed.GetValue().GetView().m_File;
        snapshot.m_CanonicalPath = observed.GetValue().GetView().m_CanonicalPath;
        observed.GetValue().Reset();
        auto bytes = ReadSceneText(path);
        if (!bytes)
            return Ant::Status::Failure(bytes.GetError());
        snapshot.m_Content = AtomicFileWriter::ComputeFingerprint(bytes.GetValue());
        auto validated = ParseMigrateValidateSceneDocument(
            SceneBytes(bytes.GetValue()), m_Impl->Services(), nullptr, path.string());
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        auto installed =
            m_Impl->Install(std::move(validated.GetValue()), SceneAssetPublication::InMemory,
                            nullptr, bytes.GetValue(), {}, true);
        if (installed)
            m_Impl->m_RestoredFile = std::move(snapshot);
        return installed;
    }
    Ant::Status EditorSceneDocument::Redo()
    {
        return m_Impl->Replay(true);
    }

    bool EditorSceneDocument::IsTransactionActive() const noexcept
    {
        return m_Impl->m_Group.has_value();
    }

    Ant::Status EditorSceneDocument::BeginTransaction()
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("a document transaction is already active");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        const auto image = m_Impl->EnsureImage();
        if (!image)
            return image;
        m_Impl->m_Group.emplace(Impl::Group{m_Impl->m_Image, m_Impl->Selection()});
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CommitTransaction()
    {
        if (!IsTransactionActive())
            return Ant::Status::Failure("no document transaction is active");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        const auto& group = *m_Impl->m_Group;
        if (m_Impl->m_Image != group.m_Start)
        {
            auto change = Ant::MakeUnique<Impl::Change>();
            Impl::MakePatch(*change, group.m_Start, m_Impl->m_Image);
            change->m_SelectionBefore = group.m_Selection;
            change->m_SelectionAfter = m_Impl->Selection();
            if (change->Cost() > Impl::MaxHistoryBytes)
                return Ant::Status::Failure("transaction exceeds the undo budget");
            m_Impl->AppendHistory(std::move(change));
        }
        m_Impl->m_Group.reset();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CancelTransaction()
    {
        if (!IsTransactionActive())
            return Ant::Status::Failure("no document transaction is active");
        auto& group = *m_Impl->m_Group;
        if (m_Impl->m_Image != group.m_Start ||
            m_Impl->m_WorldRevision != m_Impl->m_Context.GetWorld().GetMutationRevision())
        {
            auto original =
                ParseMigrateValidateSceneDocument(SceneBytes(group.m_Start), m_Impl->Services());
            if (!original)
                return Ant::Status::Failure(DescribeSceneFailure(original.GetError()));
            auto snapshot = original.GetValue().GetDocumentSnapshot();
            const auto restored =
                m_Impl->ApplyToWorld(std::move(original.GetValue()), group.m_Start, {});
            if (!restored)
                return restored;
            m_Impl->AcceptImage(group.m_Start, std::move(snapshot));
        }
        m_Impl->RestoreSelection(group.m_Selection);
        m_Impl->m_Group.reset();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CreateActor(std::string label)
    {
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            return SceneEdits::AddActor(doc, m_Impl->Services(), std::move(label), nullptr,
                                        selection);
        });
    }

    Ant::Status EditorSceneDocument::CreateMeshActor(const Ant::Asset::AssetReference& mesh)
    {
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            const auto label = fs::path(mesh.GetAssetPath().GetRelativePath()).stem().string();
            return SceneEdits::AddActor(doc, m_Impl->Services(),
                                        label.empty() ? "Static Mesh" : label, &mesh, selection);
        });
    }

    Ant::Status EditorSceneDocument::DeleteActor(SceneObjectId id)
    {
        m_Impl->m_Timing = {};
        if (auto fast = m_Impl->TryDeletePrefab(id))
            return *fast;
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            return SceneEdits::Remove(doc, m_Impl->Services(), id, true, selection);
        });
    }

    Ant::Status EditorSceneDocument::DuplicateActor(SceneObjectId id)
    {
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            return SceneEdits::DuplicateActor(doc, id, selection);
        });
    }

    Ant::Status EditorSceneDocument::RenameActor(SceneObjectId id, std::string label)
    {
        if (label.empty())
            return Ant::Status::Failure("Actor label is empty");
        if (!m_Impl->m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).IsResolved())
            return Ant::Status::Failure("Actor to rename was not found");
        return SetProperty(id, "DebugLabel", Ant::Reflection::PropertyValue::FromString(label));
    }

    Ant::Status EditorSceneDocument::SetTransform(SceneObjectId id,
                                                  const Ant::Math::Transform& transform)
    {
        const auto found = m_Impl->m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id);
        if (!found.IsResolved() || !found.m_Actor->GetRootComponent())
            return Ant::Status::Failure("Actor has no root SceneComponent");
        return SetProperty(found.m_Actor->GetRootComponent()->GetSceneObjectId(),
                           "RelativeTransform",
                           Ant::Reflection::PropertyValue::FromTransform(transform));
    }

    Ant::Status EditorSceneDocument::SetProperty(SceneObjectId id, std::string_view name,
                                                 const Ant::Reflection::PropertyValue& value)
    {
        return m_Impl->Apply(
            [&](auto& doc, auto&) {
                bool changed = false;
                const auto written = SceneEdits::WriteProperty(doc, m_Impl->Services(), id, name, value, &changed);
                return written && changed ? m_Impl->TrackPrefabProperty(doc, id, name) : written;
            },
            {id, std::string(name)});
    }

    Ant::Status EditorSceneDocument::SetTransforms(std::span<const EditorActorTransform> transforms)
    {
        if (transforms.empty())
            return Ant::Status::Failure("no actors were provided for the transform edit");
        if (transforms.size() == 1)
            return SetTransform(transforms.front().m_Actor, transforms.front().m_Transform);
        std::vector<SceneObjectId> selected;
        const auto& world = m_Impl->m_Context.GetWorld();
        for (auto handle : m_Impl->m_Context.GetSelection().GetAdditionalActors())
            if (const auto* actor = world.ResolveActor(handle))
                selected.push_back(actor->GetSceneObjectId());
        const auto primary = GetSelectedActorId();
        const auto status = m_Impl->Apply([&](auto& doc, auto&) {
            for (const auto& edit : transforms)
            {
                const auto* actor = SceneEdits::FindActor(doc, edit.m_Actor);
                if (!actor || !actor->m_RootComponentId.IsValid())
                    return Ant::Status::Failure("Actor has no root SceneComponent");
                bool changed = false;
                const auto written = SceneEdits::WriteProperty(doc, m_Impl->Services(), actor->m_RootComponentId,
                    "RelativeTransform", Ant::Reflection::PropertyValue::FromTransform(edit.m_Transform), &changed);
                if (!written)
                    return written;
                if (changed)
                {
                    const auto tracked = m_Impl->TrackPrefabProperty(doc, actor->m_RootComponentId, "RelativeTransform");
                    if (!tracked)
                        return tracked;
                }
            }
            return Ant::Status::Success();
        });
        if (status && primary.IsValid() && !selected.empty())
        {
            selected.push_back(primary);
            auto& selection = m_Impl->m_Context.GetSelection();
            selection.Clear();
            for (auto id : selected)
            {
                const auto actor = world.GetSceneObjectRegistry().ResolveActor(id);
                if (actor.IsResolved())
                    selection.ToggleSelectedActor(actor.m_Actor->GetHandle());
            }
        }
        return status;
    }

    Ant::Status EditorSceneDocument::AddComponent(SceneObjectId actor, std::string_view typeName)
    {
        return m_Impl->Apply([&](auto& doc, auto&) {
            return SceneEdits::AddComponent(doc, m_Impl->Services(), actor, typeName);
        });
    }

    Ant::Status EditorSceneDocument::RemoveComponent(SceneObjectId id)
    {
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            return SceneEdits::Remove(doc, m_Impl->Services(), id, false, selection);
        });
    }

    Ant::Status EditorSceneDocument::ReparentComponent(SceneObjectId id, SceneObjectId parent)
    {
        return m_Impl->Apply(
            [&](auto& doc, auto&) { return SceneEdits::Reparent(doc, id, parent); });
    }
} // namespace Ant::Editor
