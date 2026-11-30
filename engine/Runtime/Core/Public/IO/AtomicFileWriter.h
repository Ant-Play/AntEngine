#pragma once

#include "Misc/Guid.h"
#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::IO
{
    enum class AtomicFileOutcome : std::uint8_t
    {
        NotCommitted,
        Committed,
        Indeterminate,
    };

    enum class AtomicFileError : std::uint8_t
    {
        None,
        IoFailure,
        ValidationFailed,
        Conflict,
        UnsupportedAtomicReplace,
        CorruptRecoveryRecord,
        RecordLimitsExceeded,
        ResourceExhausted,
    };

    enum class AtomicFilePhase : std::uint8_t
    {
        ProbeBackend,
        OpenBaseline,
        CreateCandidate,
        WriteCandidate,
        FlushCandidate,
        CloseCandidate,
        ReadBackCandidate,
        ValidateCandidate,
        PersistPreReplaceRecord,
        FinalRevalidate,
        NamespaceReplace,
        Reconcile,
        PersistObservedOutcome,
        Cleanup,
    };

    enum class AtomicFileOperation : std::uint8_t
    {
        ReplaceExisting,
        InstallIfAbsent,
    };

    enum class AtomicPathRole : std::uint8_t
    {
        Record,
        Target,
        Candidate,
        Backup,
    };

    enum class AtomicPathExpectedState : std::uint8_t
    {
        ExistingRegularFile,
        AbsentLeaf,
    };

    enum class AtomicPathPurpose : std::uint8_t
    {
        RecordInspectionAndReconcile,
        ReconcileParticipant,
        ExactObjectRemoval,
    };

    enum class AtomicRecordRoleEvidenceRelation : std::uint8_t
    {
        InspectedRecord,
        BaselineTarget,
        CandidateObject,
        BackupExpectedBaseline,
    };

    inline constexpr std::size_t AtomicRecordMaxBytes = 512u * 1024u;
    inline constexpr std::uint32_t AtomicRecordMaxCompleteFrames = 64u;
    inline constexpr std::size_t AtomicRecordMaxRoles = 4u;
    inline constexpr std::size_t AtomicRecordMaxPathUtf8Bytes = 64u * 1024u;
    inline constexpr std::size_t AtomicRecordMaxProjectionStableBytes = AtomicRecordMaxBytes;
    inline constexpr std::size_t AtomicRecordMaxProjectionPathBytes =
        AtomicRecordMaxRoles * AtomicRecordMaxPathUtf8Bytes;

    struct ContentFingerprint final
    {
        std::uint64_t m_ByteCount = 0;
        std::array<std::uint8_t, 32> m_Sha256{};

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] std::string ToHexString() const;

        friend bool operator==(const ContentFingerprint&, const ContentFingerprint&) noexcept = default;
    };

    struct VolumeIdentity final
    {
        std::array<std::uint8_t, 16> m_Value{};

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] std::string ToHexString() const;

        friend bool operator==(const VolumeIdentity&, const VolumeIdentity&) noexcept = default;
    };

    struct FileIdentity final
    {
        VolumeIdentity m_Volume;
        std::array<std::uint8_t, 16> m_Value{};

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] std::string ToHexString() const;

        friend bool operator==(const FileIdentity&, const FileIdentity&) noexcept = default;
    };

    struct FileSnapshotEvidence final
    {
        std::filesystem::path m_CanonicalPath;
        VolumeIdentity m_Volume;
        FileIdentity m_File;
        ContentFingerprint m_Content;
        bool m_bPresent = false;

        friend bool operator==(const FileSnapshotEvidence&, const FileSnapshotEvidence&) = default;
    };

    struct AtomicFileEvidence final
    {
        Ant::Guid m_OperationId;
        std::string m_BackendName;
        std::filesystem::path m_TargetPath;
        std::filesystem::path m_CandidatePath;
        std::filesystem::path m_BackupPath;
        std::filesystem::path m_RecordPath;
        FileSnapshotEvidence m_Baseline;
        FileSnapshotEvidence m_Candidate;
        FileSnapshotEvidence m_ObservedTarget;
        std::vector<std::string> m_Warnings;
    };

    struct AtomicFileResult final
    {
        AtomicFileOutcome m_Outcome = AtomicFileOutcome::NotCommitted;
        AtomicFileError m_Error = AtomicFileError::None;
        AtomicFilePhase m_Phase = AtomicFilePhase::ProbeBackend;
        std::uint32_t m_NativeError = 0;
        std::string m_Reason;
        AtomicFileEvidence m_Evidence;

        [[nodiscard]] bool IsCommitted() const noexcept
        {
            return m_Outcome == AtomicFileOutcome::Committed;
        }
    };

    struct AtomicPathAuthorizationView final
    {
        std::filesystem::path m_CanonicalPath;
        std::filesystem::path m_CanonicalParentPath;
        std::string m_NormalizedLeaf;
        VolumeIdentity m_Volume;
        FileIdentity m_File;
        FileIdentity m_Parent;
        AtomicPathRole m_Role = AtomicPathRole::Target;
        AtomicPathExpectedState m_ExpectedState =
            AtomicPathExpectedState::ExistingRegularFile;
        AtomicPathPurpose m_Purpose = AtomicPathPurpose::ReconcileParticipant;
        bool m_bRegularFile = false;
        bool m_bReparsePoint = false;
        bool m_bSupportedBackend = false;
    };

    using AtomicPathAuthorizationFunction =
        bool (*)(void*, const AtomicPathAuthorizationView&) noexcept;

    // Deterministic test seams. Production requests leave this structure null.
    enum class AtomicFileTestFault : std::uint8_t
    {
        None,
        UnsupportedBackend,
        UnprovableCanonicalIdentity,
        CrossVolume,
        CreateCandidate,
        ShortWrite,
        ZeroWrite,
        FlushCandidate,
        CloseCandidate,
        ReopenCandidate,
        ShortRead,
        LongRead,
        ChangedDuringRead,
        FingerprintCandidate,
        CreateRecord,
        WriteRecord,
        FlushRecord,
        WriterRecordLimitsExceeded,
        FinalRevalidationConflict,
        InstallTargetLeafResourceExhausted,
        NamespaceNotCommitted,
        NamespaceIndeterminate,
        NamespaceFailureAfterReplacement,
        PostNamespaceResourceExhausted,
        PostCandidateProofResourceExhausted,
        PostNotCommittedCleanupResourceExhausted,
        PersistOutcome,
        Cleanup,
        ProjectionLimitsExceeded,
        ProjectionResourceExhausted,
        ProjectionFailureResultResourceExhausted,
        ProjectionCopyBadAlloc,
        ProjectionExactBounds,
        ProjectionExactAggregateBounds,
        ProjectionAggregateLimitsExceeded,
        ReconcileAfterRecoveryIntent,
        PostRecoveryRestoreResourceExhausted,
        ReconcileRecordCleanupResourceExhausted,
        ReconcileFinalResultResourceExhausted,
        ExactRemovalDispositionFailure,
        ExactRemovalCloseFailure,
    };

    struct AtomicPathAuthorizationRequest final
    {
        std::filesystem::path m_Path;
        AtomicPathRole m_Role = AtomicPathRole::Target;
        AtomicPathExpectedState m_ExpectedState =
            AtomicPathExpectedState::ExistingRegularFile;
        AtomicPathPurpose m_Purpose = AtomicPathPurpose::ReconcileParticipant;
        void* m_Context = nullptr;
        AtomicPathAuthorizationFunction m_Authorize = nullptr;
        AtomicFileTestFault m_TestFault = AtomicFileTestFault::None;
    };

    struct AtomicFileTestHooks final
    {
        using CheckpointFunction = void (*)(void*, AtomicFilePhase) noexcept;

        AtomicFileTestFault m_Fault = AtomicFileTestFault::None;
        Ant::Guid m_OperationId;
        void* m_CheckpointContext = nullptr;
        CheckpointFunction m_Checkpoint = nullptr;
    };

    using AtomicFileValidator = std::function<Ant::Status(std::string_view)>;

    struct AtomicFileRequest final
    {
        std::filesystem::path m_TargetPath;
        std::filesystem::path m_RecordDirectory;
        std::string_view m_Content;
        AtomicFileOperation m_Operation = AtomicFileOperation::ReplaceExisting;
        AtomicFileValidator m_Validator;
        const AtomicFileTestHooks* m_TestHooks = nullptr;
    };

    class AtomicFileWriter;

    struct AtomicRecordRoleProjection final
    {
        AtomicPathRole m_Role = AtomicPathRole::Record;
        AtomicPathExpectedState m_ExpectedState =
            AtomicPathExpectedState::ExistingRegularFile;
        AtomicRecordRoleEvidenceRelation m_EvidenceRelation =
            AtomicRecordRoleEvidenceRelation::InspectedRecord;
        std::string m_PathUtf8;
        VolumeIdentity m_ClaimedVolume;
        FileIdentity m_ClaimedFile;
        ContentFingerprint m_ClaimedContent;
        bool m_bHasClaimedSnapshot = false;
    };

    class AtomicRecordManifestProjection final
    {
    public:
        AtomicRecordManifestProjection() noexcept;
        AtomicRecordManifestProjection(const AtomicRecordManifestProjection& other);
        AtomicRecordManifestProjection& operator=(
            const AtomicRecordManifestProjection& other);
        AtomicRecordManifestProjection(AtomicRecordManifestProjection&& other) noexcept;
        AtomicRecordManifestProjection& operator=(
            AtomicRecordManifestProjection&& other) noexcept;
        ~AtomicRecordManifestProjection();

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] Ant::Guid GetOperationId() const noexcept;
        [[nodiscard]] AtomicFileOperation GetOperation() const noexcept;
        [[nodiscard]] AtomicFilePhase GetLastCompletePhase() const noexcept;
        [[nodiscard]] std::uint32_t GetCompleteFrameCount() const noexcept;
        [[nodiscard]] VolumeIdentity GetRecordVolumeIdentity() const noexcept;
        [[nodiscard]] FileIdentity GetRecordFileIdentity() const noexcept;
        [[nodiscard]] ContentFingerprint GetRecordSnapshotContent() const noexcept;
        [[nodiscard]] ContentFingerprint GetCompletePrefixEvidence() const noexcept;
        [[nodiscard]] std::optional<AtomicFileOutcome> GetObservedOutcome() const noexcept;
        [[nodiscard]] std::span<const AtomicRecordRoleProjection> GetRoles() const noexcept;
        [[nodiscard]] std::span<const std::uint8_t> GetStablePrefixBytes() const noexcept;

    private:
        struct Impl;
        explicit AtomicRecordManifestProjection(Ant::UniquePtr<Impl> impl) noexcept;
        Ant::UniquePtr<Impl> m_Impl;

        friend class InspectedAtomicRecordManifest;
    };

    using AtomicRecordManifestProjectionResult =
        Ant::Result<AtomicRecordManifestProjection, AtomicFileResult>;

    class AuthorizedAtomicPath final
    {
    public:
        AuthorizedAtomicPath() noexcept;
        AuthorizedAtomicPath(const AuthorizedAtomicPath&) = delete;
        AuthorizedAtomicPath& operator=(const AuthorizedAtomicPath&) = delete;
        AuthorizedAtomicPath(AuthorizedAtomicPath&& other) noexcept;
        AuthorizedAtomicPath& operator=(AuthorizedAtomicPath&& other) noexcept;
        ~AuthorizedAtomicPath();

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] const AtomicPathAuthorizationView& GetView() const noexcept;
        void Reset() noexcept;

    private:
        struct Impl;

        explicit AuthorizedAtomicPath(Ant::UniquePtr<Impl> impl) noexcept;

        Ant::UniquePtr<Impl> m_Impl;

        friend class AtomicFileWriter;
    };

    class InspectedAtomicRecordManifest final
    {
    public:
        InspectedAtomicRecordManifest() noexcept;
        InspectedAtomicRecordManifest(const InspectedAtomicRecordManifest&) = delete;
        InspectedAtomicRecordManifest& operator=(const InspectedAtomicRecordManifest&) = delete;
        InspectedAtomicRecordManifest(InspectedAtomicRecordManifest&& other) noexcept;
        InspectedAtomicRecordManifest& operator=(InspectedAtomicRecordManifest&& other) noexcept;
        ~InspectedAtomicRecordManifest();

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] Ant::Guid GetOperationId() const noexcept;
        [[nodiscard]] AtomicFileOperation GetOperation() const noexcept;
        [[nodiscard]] const AtomicFileEvidence& GetEvidence() const noexcept;
        [[nodiscard]] const FileSnapshotEvidence& GetRecordSnapshot() const noexcept;
        [[nodiscard]] AtomicRecordManifestProjectionResult CopyDetachedProjection() const;
        void Reset() noexcept;

    private:
        struct Impl;

        explicit InspectedAtomicRecordManifest(Ant::UniquePtr<Impl> impl) noexcept;

        Ant::UniquePtr<Impl> m_Impl;

        friend class AtomicFileWriter;
    };

    class AuthorizedAtomicReconcile final
    {
    public:
        AuthorizedAtomicReconcile() noexcept;
        AuthorizedAtomicReconcile(const AuthorizedAtomicReconcile&) = delete;
        AuthorizedAtomicReconcile& operator=(const AuthorizedAtomicReconcile&) = delete;
        AuthorizedAtomicReconcile(AuthorizedAtomicReconcile&& other) noexcept;
        AuthorizedAtomicReconcile& operator=(AuthorizedAtomicReconcile&& other) noexcept;
        ~AuthorizedAtomicReconcile();

        [[nodiscard]] bool IsValid() const noexcept;

    private:
        struct Impl;

        explicit AuthorizedAtomicReconcile(Ant::UniquePtr<Impl> impl) noexcept;

        Ant::UniquePtr<Impl> m_Impl;

        friend class AtomicFileWriter;
    };

    class ExactObjectRemovalCapability final
    {
    public:
        ExactObjectRemovalCapability() noexcept;
        ExactObjectRemovalCapability(const ExactObjectRemovalCapability&) = delete;
        ExactObjectRemovalCapability& operator=(const ExactObjectRemovalCapability&) = delete;
        ExactObjectRemovalCapability(ExactObjectRemovalCapability&& other) noexcept;
        ExactObjectRemovalCapability& operator=(ExactObjectRemovalCapability&& other) noexcept;
        ~ExactObjectRemovalCapability();

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] const AtomicFileResult& Execute() noexcept;

    private:
        struct Impl;

        explicit ExactObjectRemovalCapability(Ant::UniquePtr<Impl> impl) noexcept;

        Ant::UniquePtr<Impl> m_Impl;

        friend class AtomicFileWriter;
    };

    class PreparedAtomicFile final
    {
    public:
        PreparedAtomicFile(const PreparedAtomicFile&) = delete;
        PreparedAtomicFile& operator=(const PreparedAtomicFile&) = delete;
        PreparedAtomicFile(PreparedAtomicFile&& other) noexcept;
        PreparedAtomicFile& operator=(PreparedAtomicFile&& other) noexcept;
        ~PreparedAtomicFile();

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] const AtomicFileEvidence& GetEvidence() const noexcept;

    private:
        struct Impl;

        explicit PreparedAtomicFile(Ant::UniquePtr<Impl> impl) noexcept;

        Ant::UniquePtr<Impl> m_Impl;

        friend class AtomicFileWriter;
    };

    using AtomicFilePrepareResult = Ant::Result<PreparedAtomicFile, AtomicFileResult>;

    using AtomicPathAuthorizationResult =
        Ant::Result<AuthorizedAtomicPath, AtomicFileResult>;
    using AtomicRecordInspectionResult =
        Ant::Result<InspectedAtomicRecordManifest, AtomicFileResult>;
    using AtomicReconcileAuthorizationResult =
        Ant::Result<AuthorizedAtomicReconcile, AtomicFileResult>;
    using ExactObjectRemovalPrepareResult =
        Ant::Result<ExactObjectRemovalCapability, AtomicFileResult>;

    struct AtomicFileCommitResult final
    {
        AtomicFileResult m_Result;
        ExactObjectRemovalCapability m_InstalledObjectRemoval;
    };

    class AtomicFileWriter final
    {
    public:
        [[nodiscard]] static ContentFingerprint ComputeFingerprint(std::string_view bytes) noexcept;
        [[nodiscard]] static AtomicPathAuthorizationResult AuthorizePath(
            const AtomicPathAuthorizationRequest& request);
        [[nodiscard]] static AtomicRecordInspectionResult InspectRecordManifestReadOnly(
            AuthorizedAtomicPath&& authorizedRecord);
        [[nodiscard]] static AtomicReconcileAuthorizationResult BindAuthorizedReconcile(
            InspectedAtomicRecordManifest&& manifest,
            std::vector<AuthorizedAtomicPath>&& completeAuthorizedRoles);
        [[nodiscard]] static AtomicFileResult ReconcileAuthorized(
            AuthorizedAtomicReconcile&& authorized) noexcept;
        [[nodiscard]] static ExactObjectRemovalPrepareResult PrepareExactObjectRemoval(
            AuthorizedAtomicPath&& authorizedObject,
            Ant::Guid operationId,
            FileIdentity expectedIdentity,
            ContentFingerprint expectedContent);
        [[nodiscard]] static AtomicFilePrepareResult Prepare(const AtomicFileRequest& request);
        [[nodiscard]] static AtomicFileCommitResult Commit(
            PreparedAtomicFile&& prepared) noexcept;
        [[nodiscard]] static AtomicFileCommitResult Write(
            const AtomicFileRequest& request) noexcept;
    };
}
