#include "AssetDependencyExtractor.h"
#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "PreparedAssetAcquisition.h"
#include "PreparedAssetManagerRebind.h"
#include "PreparedAssetRegistryUpdate.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
    using Ant::Asset::AssetAcquisitionLedger;
    using Ant::Asset::AssetManager;
    using Ant::Asset::AssetRegistry;
    using Ant::Asset::AssetStateCommitPermit;
    using Ant::Asset::PreparedAssetAcquisitionPublication;
    using Ant::Asset::PreparedAssetManagerRebind;
    using Ant::Asset::PreparedAssetRegistryPublication;

    static_assert(!std::is_copy_constructible_v<PreparedAssetRegistryPublication>);
    static_assert(std::is_nothrow_move_constructible_v<PreparedAssetRegistryPublication>);
    static_assert(!std::is_copy_constructible_v<PreparedAssetManagerRebind>);
    static_assert(std::is_nothrow_move_constructible_v<PreparedAssetManagerRebind>);
    static_assert(!std::is_copy_constructible_v<PreparedAssetAcquisitionPublication>);
    static_assert(std::is_nothrow_move_constructible_v<PreparedAssetAcquisitionPublication>);
    static_assert(!std::is_copy_constructible_v<AssetAcquisitionLedger>);
    static_assert(std::is_nothrow_move_constructible_v<AssetAcquisitionLedger>);
    static_assert(!std::is_copy_constructible_v<AssetStateCommitPermit>);
    static_assert(std::is_nothrow_move_constructible_v<AssetStateCommitPermit>);
    static_assert(std::is_nothrow_move_constructible_v<Ant::Asset::LoadedAsset>);
    static_assert(std::is_nothrow_move_assignable_v<Ant::Asset::LoadedAsset>);

    static_assert(noexcept(std::declval<AssetRegistry&>().PublishPreparedPublication(
        std::declval<PreparedAssetRegistryPublication&&>())));
    static_assert(noexcept(std::declval<AssetManager&>()
                               .AcquirePreparedAcquisitionCommitPermit(
                                   std::declval<PreparedAssetAcquisitionPublication&&>())));
    static_assert(noexcept(std::declval<AssetManager&>().AcquirePreparedRebindCommitPermit(
        std::declval<AssetRegistry&>(),
        std::declval<PreparedAssetRegistryPublication&&>(),
        std::declval<PreparedAssetManagerRebind&&>())));
    static_assert(noexcept(std::declval<AssetStateCommitPermit&>().AbortBeforePublication()));
    static_assert(noexcept(
        std::declval<AssetStateCommitPermit&>().PublishLedgerReplacementAtCommitHook(
            std::declval<AssetAcquisitionLedger&>())));
    static_assert(
        noexcept(std::declval<AssetStateCommitPermit&>().CompleteAfterActivation()));
    static_assert(noexcept(std::declval<AssetManager&>().DrainDeferredRetiredReleases()));
    static_assert(noexcept(std::declval<AssetManager&>().RetireLedgerForTeardown(
        std::declval<AssetAcquisitionLedger&&>())));

    class ScopedAssetPublicationRoot final
    {
    public:
        explicit ScopedAssetPublicationRoot(std::string_view name)
            : m_Path(
                  std::filesystem::temp_directory_path() /
                  (std::string(name) + "-" +
                   std::to_string(
                       std::chrono::steady_clock::now().time_since_epoch().count())))
        {
            std::error_code error;
            std::filesystem::remove_all(m_Path, error);
            REQUIRE_FALSE(error);
            std::filesystem::create_directories(m_Path);
        }

        ScopedAssetPublicationRoot(const ScopedAssetPublicationRoot&) = delete;
        ScopedAssetPublicationRoot& operator=(const ScopedAssetPublicationRoot&) = delete;

        ~ScopedAssetPublicationRoot()
        {
            std::error_code error;
            std::filesystem::remove_all(m_Path, error);
        }

        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept
        {
            return m_Path;
        }

        void Write(std::string_view relativePath, std::string_view content) const
        {
            const std::filesystem::path path = m_Path / relativePath;
            std::filesystem::create_directories(path.parent_path());
            std::ofstream output(path, std::ios::binary);
            REQUIRE(output);
            output.write(content.data(), static_cast<std::streamsize>(content.size()));
            REQUIRE(output.good());
        }

    private:
        std::filesystem::path m_Path;
    };

    [[nodiscard]] Ant::Asset::AssetId ParseAssetId(std::string_view text)
    {
        auto result = Ant::Asset::AssetId::Parse(text);
        REQUIRE(result.HasValue());
        return result.GetValue();
    }

    [[nodiscard]] Ant::Asset::AssetPath ParseAssetPath(std::string_view text)
    {
        auto result = Ant::Asset::AssetPath::Parse(text);
        REQUIRE(result.HasValue());
        return result.GetValue();
    }

    [[nodiscard]] Ant::Asset::AssetReference MakePersistentReference(
        std::string_view id,
        std::string_view path,
        Ant::Asset::AssetType type)
    {
        return Ant::Asset::AssetReference::FromIdAndPath(
            ParseAssetId(id),
            ParseAssetPath(path),
            type);
    }

    class RecordingDependencyExtractor final
        : public Ant::Asset::IAssetDependencyExtractor
    {
    public:
        explicit RecordingDependencyExtractor(Ant::Asset::AssetType type) noexcept
            : m_Type(type)
        {
        }

        [[nodiscard]] Ant::Asset::AssetType GetAssetType() const noexcept override
        {
            return m_Type;
        }

        [[nodiscard]] Ant::Asset::AssetDependencyExtractionResult ExtractDependencies(
            const Ant::Asset::AssetDependencyExtractionRequest& request) const override
        {
            ++m_CallCount;
            m_LastData = request.m_AssetData;
            m_LastRootKind = request.m_RootKind;
            m_LastContent.assign(
                request.m_AuthoritativeContent.begin(),
                request.m_AuthoritativeContent.end());

            if (m_RegistryToClear != nullptr)
            {
                m_RegistryToClear->Clear();
            }
            if (m_bThrow)
            {
                throw std::runtime_error("injected dependency extractor failure");
            }
            if (m_bReturnFailure)
            {
                return Ant::Asset::AssetDependencyExtractionResult::Failure(
                    Ant::Asset::AssetDependencyExtractionError{
                        .m_Code = m_FailureCode,
                        .m_Message = "injected invalid authoritative content",
                    });
            }
            return Ant::Asset::AssetDependencyExtractionResult::Success(m_Dependencies);
        }

        Ant::Asset::AssetType m_Type = Ant::Asset::AssetType::Unknown;
        std::vector<Ant::Asset::AssetReference> m_Dependencies;
        Ant::Asset::AssetRegistry* m_RegistryToClear = nullptr;
        bool m_bThrow = false;
        bool m_bReturnFailure = false;
        Ant::Asset::AssetDependencyExtractionErrorCode m_FailureCode =
            Ant::Asset::AssetDependencyExtractionErrorCode::InvalidContent;
        mutable std::size_t m_CallCount = 0;
        mutable Ant::Asset::AssetData m_LastData;
        mutable Ant::Asset::AssetDependencyExtractionRootKind m_LastRootKind =
            Ant::Asset::AssetDependencyExtractionRootKind::RegisteredAsset;
        mutable std::vector<std::byte> m_LastContent;
    };

    struct PreparedCleanupRegistryProbe final
    {
        Ant::Asset::AssetRegistry* m_Registry = nullptr;
        Ant::Asset::AssetPath m_ExpectedPath;
        Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>
            m_RegistrationExtractor;
        std::uint64_t m_ExpectedRevision = 0;
        std::uint64_t m_ExpectedConfigurationRevision = 0;
        Ant::Asset::AssetDependencyExtractorRegistrationStatus m_RegistrationStatus =
            Ant::Asset::AssetDependencyExtractorRegistrationStatus::Registered;
        bool m_bInvoked = false;
        bool m_bObservedMutationActive = false;
        bool m_bSnapshotReadable = false;
        bool m_bClearBlocked = false;
    };

    class PreparedCleanupReentrantStaticMesh final
        : public Ant::Asset::StaticMeshAsset
    {
    public:
        explicit PreparedCleanupReentrantStaticMesh(
            PreparedCleanupRegistryProbe& probe) noexcept
            : m_Probe(&probe)
        {
        }

        ~PreparedCleanupReentrantStaticMesh()
        {
            if (m_Probe == nullptr || m_Probe->m_bInvoked)
            {
                return;
            }
            PreparedCleanupRegistryProbe& probe = *m_Probe;
            probe.m_bInvoked = true;
            probe.m_bObservedMutationActive = probe.m_Registry->IsMutationActive();
            probe.m_bSnapshotReadable =
                probe.m_Registry->FindByPath(probe.m_ExpectedPath) != nullptr;
            probe.m_Registry->Clear();
            probe.m_bClearBlocked =
                probe.m_Registry->GetRevision() == probe.m_ExpectedRevision &&
                probe.m_Registry->GetExtractorConfigurationRevision() ==
                    probe.m_ExpectedConfigurationRevision &&
                probe.m_Registry->FindByPath(probe.m_ExpectedPath) != nullptr;
            probe.m_RegistrationStatus =
                probe.m_Registry
                    ->RegisterDependencyExtractor(
                        Ant::Asset::AssetType::Texture,
                        probe.m_RegistrationExtractor)
                    .m_Status;
        }

    private:
        PreparedCleanupRegistryProbe* m_Probe = nullptr;
    };

    struct DeferredDrainReentryProbe final
    {
        Ant::Asset::AssetManager* m_Manager = nullptr;
        const Ant::Asset::AssetRegistry* m_Registry = nullptr;
        const Ant::Asset::AssetImporter* m_Importer = nullptr;
        Ant::Asset::AssetPath m_RetainedPath;
        Ant::Asset::AssetHandle m_RetainedHandle;
        Ant::Asset::AssetHandle m_SelfHandle;
        Ant::Asset::AssetLoadResult m_Load;
        std::size_t m_LoadedCount = 0;
        std::size_t m_PathCacheCount = 0;
        std::size_t m_IdCacheCount = 0;
        std::uint32_t m_RetainedReferenceCount = 0;
        bool m_bRetainedLoaded = false;
        bool m_bRetainedResolved = false;
        bool m_bFoundRetained = false;
        bool m_bReferenceVisible = false;
        bool m_bDeferredVisible = false;
        bool m_bReleaseSucceeded = false;
        bool m_bInvoked = false;
    };

    class DeferredDrainReentrantStaticMesh final
        : public Ant::Asset::StaticMeshAsset
    {
    public:
        explicit DeferredDrainReentrantStaticMesh(
            DeferredDrainReentryProbe& probe) noexcept
            : m_Probe(&probe)
        {
        }

        ~DeferredDrainReentrantStaticMesh()
        {
            if (m_Probe == nullptr || m_Probe->m_bInvoked)
            {
                return;
            }
            DeferredDrainReentryProbe& probe = *m_Probe;
            probe.m_bInvoked = true;
            probe.m_LoadedCount = probe.m_Manager->GetLoadedCount();
            probe.m_PathCacheCount =
                probe.m_Manager->GetPathCacheEntryCountForTesting();
            probe.m_IdCacheCount =
                probe.m_Manager->GetIdCacheEntryCountForTesting();
            probe.m_bRetainedLoaded =
                probe.m_Manager->IsLoaded(probe.m_RetainedHandle);
            probe.m_bRetainedResolved =
                probe.m_Manager->ResolveStaticMesh(probe.m_RetainedHandle) != nullptr;
            probe.m_bFoundRetained =
                probe.m_Manager->FindLoadedHandle(probe.m_RetainedPath).IsValid();
            probe.m_bReferenceVisible =
                probe.m_Manager->GetAssetReference(probe.m_RetainedHandle).IsValid();
            probe.m_RetainedReferenceCount =
                probe.m_Manager->GetReferenceCountForTesting(
                    probe.m_RetainedHandle);
            probe.m_bDeferredVisible =
                probe.m_Manager->HasDeferredRetiredReleases();
            probe.m_Load = probe.m_Manager->Load(probe.m_RetainedPath);
            probe.m_bReleaseSucceeded =
                probe.m_Manager->Release(probe.m_RetainedHandle);
            probe.m_Manager->Reset(*probe.m_Registry, *probe.m_Importer);
        }

    private:
        DeferredDrainReentryProbe* m_Probe = nullptr;
    };

    [[nodiscard]] std::vector<std::byte> BytesOf(std::string_view text)
    {
        const auto* begin = reinterpret_cast<const std::byte*>(text.data());
        return std::vector<std::byte>(begin, begin + text.size());
    }
}

TEST_CASE(
    "Task 8 staged asset publication public types are usable",
    "[Asset][Publication][Traits]")
{
    AssetAcquisitionLedger ledger;
    CHECK(ledger.IsEmpty());
    CHECK(ledger.GetKind() == Ant::Asset::AssetAcquisitionLedgerKind::Empty);
    CHECK(ledger.GetScene() == nullptr);
    CHECK(ledger.GetDependencies().empty());
}

TEST_CASE(
    "AssetImporter forwards call-scoped authoritative content",
    "[Asset][Publication][Importer]")
{
    Ant::Asset::AssetImporter importer;
    std::vector<std::byte> observedContent;
    importer.Register(
        Ant::Asset::AssetType::Scene,
        ".antscene",
        [&observedContent](const Ant::Asset::AssetImportRequest& request)
        {
            observedContent.assign(
                request.m_AuthoritativeContent.begin(),
                request.m_AuthoritativeContent.end());
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Scene;
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });

    Ant::Asset::AssetData scene;
    scene.m_Type = Ant::Asset::AssetType::Scene;
    scene.m_SourceFile = "Scene.antscene";
    const std::vector<std::byte> authoritative = BytesOf("authoritative-generation");
    REQUIRE(importer.Import(scene, authoritative).IsValid());
    CHECK(observedContent == authoritative);

    REQUIRE(importer.Import(scene).IsValid());
    CHECK(observedContent.empty());
}

TEST_CASE(
    "Importer callbacks latch every AssetManager ownership entry",
    "[Asset][Publication][Acquisition][ImporterReentry]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-ImporterReentry");
    root.Write("Target.antmesh", "target-mesh");
    root.Write(
        "Target.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");

    const Ant::Asset::AssetReference target = MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Target.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { target };
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "ImporterReentry",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);

    std::function<void()> reentrantOperation;
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [&reentrantOperation](const Ant::Asset::AssetImportRequest& request)
        {
            REQUIRE(reentrantOperation);
            reentrantOperation();
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetAcquisitionLedger currentLedger;
    Ant::Asset::AssetAcquisitionLedger retirementLedger;
    const auto runOuterPreparation = [&]
    {
        const std::uint64_t managerRevision = manager.GetMutationRevision();
        auto outer = manager.PreparePathlessSceneDependencyAcquisitionReplacement({
            .m_AuthoritativeSceneContent = BytesOf("authoritative-scene"),
            .m_CurrentLedger = &currentLedger,
        });
        REQUIRE_FALSE(outer.HasValue());
        CHECK(
            outer.GetError().m_Code ==
            Ant::Asset::AssetAcquisitionPrepareErrorCode::ImporterOwnershipViolation);
        CHECK(manager.GetMutationRevision() == managerRevision);
        CHECK(manager.GetLoadedCount() == 0);
        CHECK_FALSE(registry.IsMutationActive());
    };

    SECTION("compatible rebind preparation")
    {
        auto candidate = registry.PrepareContentRoots(
            "ImporterReentryCandidate",
            std::vector<Ant::Asset::AssetContentRoot>{
                { .m_Name = "Game", .m_Path = root.GetPath() },
            });
        REQUIRE(candidate.HasValue());
        reentrantOperation = [&]
        {
            const auto result = manager.PrepareCompatibleRebind(candidate.GetValue());
            CHECK_FALSE(result.HasValue());
            CHECK(
                result.GetError().m_Code ==
                Ant::Asset::AssetManagerRebindPrepareError::ManagerBusy);
            CHECK(candidate.GetValue().IsPrepared());
        };
        runOuterPreparation();
    }
    SECTION("ordinary acquisition preparation")
    {
        reentrantOperation = [&]
        {
            const auto result = manager.PrepareAcquisitionReplacement({
                .m_CurrentLedger = &currentLedger,
            });
            CHECK_FALSE(result.HasValue());
            CHECK(
                result.GetError().m_Code ==
                Ant::Asset::AssetAcquisitionPrepareErrorCode::ManagerBusy);
        };
        runOuterPreparation();
    }
    SECTION("pathless acquisition validation")
    {
        reentrantOperation = [&]
        {
            const auto result =
                manager.PreparePathlessSceneDependencyAcquisitionReplacement({
                    .m_CurrentLedger = &currentLedger,
                });
            CHECK_FALSE(result.HasValue());
            CHECK(
                result.GetError().m_Code ==
                Ant::Asset::AssetAcquisitionPrepareErrorCode::ManagerBusy);
        };
        runOuterPreparation();
    }
    SECTION("deferred retirement drain")
    {
        reentrantOperation = [&] { manager.DrainDeferredRetiredReleases(); };
        runOuterPreparation();
    }
    SECTION("ledger retirement")
    {
        reentrantOperation = [&]
        {
            manager.RetireLedgerForTeardown(std::move(retirementLedger));
            CHECK(retirementLedger.IsEmpty());
        };
        runOuterPreparation();
    }
    SECTION("invalid release")
    {
        reentrantOperation = [&] { CHECK_FALSE(manager.Release({})); };
        runOuterPreparation();
    }
}

TEST_CASE(
    "Importer callbacks cannot consume a prepared acquisition token",
    "[Asset][Publication][Acquisition][ImporterReentry][Token]")
{
    Ant::Asset::AssetRegistry donorRegistry;
    Ant::Asset::AssetImporter donorImporter;
    Ant::Asset::AssetManager donorManager(donorRegistry, donorImporter);
    Ant::Asset::AssetAcquisitionLedger donorLedger;
    auto donorPreparation = donorManager.PrepareAcquisitionReplacement({
        .m_CurrentLedger = &donorLedger,
    });
    REQUIRE(donorPreparation.HasValue());
    auto& donorToken = donorPreparation.GetValue();
    REQUIRE(donorToken.IsPrepared());

    ScopedAssetPublicationRoot root("AntAssetPublication-ImporterAcquireToken");
    root.Write("Target.antmesh", "target-mesh");
    root.Write(
        "Target.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Target.antmesh",
        Ant::Asset::AssetType::StaticMesh) };
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "ImporterAcquireToken",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);

    Ant::Asset::AssetStateCommitPermitStatus observedStatus =
        Ant::Asset::AssetStateCommitPermitStatus::PermitAcquired;
    Ant::Asset::AssetImporter importer;
    Ant::Asset::AssetManager* manager = nullptr;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [&](const Ant::Asset::AssetImportRequest& request)
        {
            observedStatus = manager->AcquirePreparedAcquisitionCommitPermit(
                std::move(donorToken)).m_Status;
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager targetManager(registry, importer);
    manager = &targetManager;
    Ant::Asset::AssetAcquisitionLedger currentLedger;

    auto outer = targetManager.PreparePathlessSceneDependencyAcquisitionReplacement({
        .m_AuthoritativeSceneContent = BytesOf("authoritative-scene"),
        .m_CurrentLedger = &currentLedger,
    });
    REQUIRE_FALSE(outer.HasValue());
    CHECK(
        outer.GetError().m_Code ==
        Ant::Asset::AssetAcquisitionPrepareErrorCode::ImporterOwnershipViolation);
    CHECK(observedStatus == Ant::Asset::AssetStateCommitPermitStatus::Busy);
    CHECK(donorToken.IsPrepared());
    CHECK_FALSE(registry.IsMutationActive());
}

TEST_CASE(
    "Importer callbacks cannot consume paired rebind tokens",
    "[Asset][Publication][Rebind][ImporterReentry][Token]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-ImporterRebindToken");
    root.Write("Target.antmesh", "target-mesh");
    root.Write(
        "Target.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    const std::vector<Ant::Asset::AssetContentRoot> roots{
        { .m_Name = "Game", .m_Path = root.GetPath() },
    };

    Ant::Asset::AssetRegistry donorRegistry;
    REQUIRE(donorRegistry.ScanContentRoots("Donor", roots).m_bPublished);
    Ant::Asset::AssetImporter donorImporter;
    Ant::Asset::AssetManager donorManager(donorRegistry, donorImporter);
    auto donorRegistryPreparation =
        donorRegistry.PrepareContentRoots("DonorCandidate", roots);
    REQUIRE(donorRegistryPreparation.HasValue());
    auto donorRebind = donorManager.PrepareCompatibleRebind(
        donorRegistryPreparation.GetValue());
    REQUIRE(donorRebind.HasValue());

    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Target.antmesh",
        Ant::Asset::AssetType::StaticMesh) };
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(registry.ScanContentRoots("Target", roots).m_bPublished);

    Ant::Asset::AssetStateCommitPermitStatus observedStatus =
        Ant::Asset::AssetStateCommitPermitStatus::PermitAcquired;
    Ant::Asset::AssetImporter importer;
    Ant::Asset::AssetManager* manager = nullptr;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [&](const Ant::Asset::AssetImportRequest& request)
        {
            observedStatus = manager->AcquirePreparedRebindCommitPermit(
                donorRegistry,
                std::move(donorRegistryPreparation.GetValue()),
                std::move(donorRebind.GetValue())).m_Status;
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager targetManager(registry, importer);
    manager = &targetManager;
    Ant::Asset::AssetAcquisitionLedger currentLedger;

    auto outer = targetManager.PreparePathlessSceneDependencyAcquisitionReplacement({
        .m_AuthoritativeSceneContent = BytesOf("authoritative-scene"),
        .m_CurrentLedger = &currentLedger,
    });
    REQUIRE_FALSE(outer.HasValue());
    CHECK(
        outer.GetError().m_Code ==
        Ant::Asset::AssetAcquisitionPrepareErrorCode::ImporterOwnershipViolation);
    CHECK(observedStatus == Ant::Asset::AssetStateCommitPermitStatus::Busy);
    CHECK(donorRegistryPreparation.GetValue().IsPrepared());
    CHECK(donorRebind.GetValue().IsPrepared());
    CHECK_FALSE(registry.IsMutationActive());
}

TEST_CASE(
    "Pathless acquisition prepares exact dependency handles and publishes only at the hook",
    "[Asset][Publication][Acquisition][Pathless]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-Pathless");
    root.Write("Dependency.antmesh", "detached-mesh-payload");
    root.Write(
        "Dependency.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");

    const Ant::Asset::AssetReference dependency = MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Dependency.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { dependency };

    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "Pathless",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        Ant::Asset::AssetContentRoot{
                            .m_Name = "Game",
                            .m_Path = root.GetPath(),
                        },
                    })
            .m_bPublished);

    std::size_t importCount = 0;
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [&importCount](const Ant::Asset::AssetImportRequest& request)
        {
            ++importCount;
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetAcquisitionLedger liveLedger;
    std::vector<std::byte> authoritative = BytesOf("current-v2-authoritative-scene");
    const std::vector<std::byte> expectedAuthoritative = authoritative;
    const std::uint64_t managerRevision = manager.GetMutationRevision();

    auto preparation = manager.PreparePathlessSceneDependencyAcquisitionReplacement(
        Ant::Asset::PathlessSceneDependencyAcquisitionRequest{
            .m_AuthoritativeSceneContent = authoritative,
            .m_CurrentLedger = &liveLedger,
        });
    REQUIRE(preparation.HasValue());
    auto& token = preparation.GetValue();
    REQUIRE(token.IsPrepared());
    CHECK(
        token.GetPreparedLedgerKind() ==
        Ant::Asset::AssetAcquisitionLedgerKind::PathlessSceneDependencies);
    CHECK(token.GetPreparedScene() == nullptr);
    REQUIRE(token.GetPreparedDependencies().size() == 1);
    const Ant::Asset::AssetHandle preparedDependency =
        token.GetPreparedDependencies()[0].m_Handle;
    CHECK(token.GetPreparedDependencies()[0].m_Reference == dependency);
    CHECK(preparedDependency.IsValid());
    CHECK(std::ranges::equal(
        token.GetOwnedAuthoritativeSceneContent(),
        expectedAuthoritative));
    CHECK(std::ranges::any_of(
        token.GetAuthoritativeSceneContentDigest(),
        [](std::byte value) { return value != std::byte{ 0 }; }));
    CHECK(manager.GetLoadedCount() == 0);
    CHECK_FALSE(manager.IsLoaded(preparedDependency));
    CHECK_FALSE(manager.FindLoadedHandle(dependency.GetAssetPath()).IsValid());
    CHECK(manager.GetMutationRevision() == managerRevision);
    CHECK(importCount == 1);
    CHECK(extractor->m_CallCount == 1);
    CHECK(
        extractor->m_LastRootKind ==
        Ant::Asset::AssetDependencyExtractionRootKind::PathlessAuthoritativeScene);
    CHECK(extractor->m_LastData.m_Type == Ant::Asset::AssetType::Scene);
    CHECK_FALSE(extractor->m_LastData.m_Id.IsPersistent());
    CHECK_FALSE(extractor->m_LastData.m_Path.IsValid());
    CHECK(extractor->m_LastData.m_SourceFile.empty());
    CHECK(extractor->m_LastContent == expectedAuthoritative);

    std::fill(authoritative.begin(), authoritative.end(), std::byte{ 0 });
    CHECK(std::ranges::equal(
        token.GetOwnedAuthoritativeSceneContent(),
        expectedAuthoritative));

    Ant::Asset::AssetStateCommitPermitResult permitResult =
        manager.AcquirePreparedAcquisitionCommitPermit(std::move(token));
    REQUIRE(permitResult.IsValid());
    REQUIRE(registry.IsMutationActive());
    CHECK_FALSE(token.IsPrepared());
    CHECK(permitResult.m_Permit.HasLedgerReplacement());
    CHECK(manager.GetLoadedCount() == 0);

    const std::uint64_t lockedRegistryRevision = registry.GetRevision();
    const std::uint64_t lockedConfigurationRevision =
        registry.GetExtractorConfigurationRevision();
    const Ant::Asset::AssetData* lockedDependency =
        registry.FindByPath(dependency.GetAssetPath());
    REQUIRE(lockedDependency != nullptr);

    registry.Clear();
    CHECK(registry.GetRevision() == lockedRegistryRevision);
    CHECK(registry.FindByPath(dependency.GetAssetPath()) == lockedDependency);

    auto blockedExtractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::StaticMesh);
    const auto blockedRegistration = registry.RegisterDependencyExtractor(
        Ant::Asset::AssetType::StaticMesh,
        Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(blockedExtractor));
    CHECK(
        blockedRegistration.m_Status ==
        Ant::Asset::AssetDependencyExtractorRegistrationStatus::RegistryBusy);
    CHECK(
        registry.GetExtractorConfigurationRevision() ==
        lockedConfigurationRevision);

    const auto blockedScan = registry.ScanContentRoots("BlockedWhilePermitted", {});
    CHECK_FALSE(blockedScan.m_bPublished);
    CHECK(registry.GetRevision() == lockedRegistryRevision);

    CHECK_THROWS_AS(
        [&registry]()
        {
            Ant::Asset::AssetRegistry moved(std::move(registry));
            (void)moved;
        }(),
        std::logic_error);
    Ant::Asset::AssetRegistry moveAssignmentTarget;
    CHECK_THROWS_AS(
        moveAssignmentTarget = std::move(registry),
        std::logic_error);
    CHECK(registry.FindByPath(dependency.GetAssetPath()) == lockedDependency);

    permitResult.m_Permit.PublishLedgerReplacementAtCommitHook(liveLedger);
    CHECK(registry.IsMutationActive());
    CHECK(manager.GetLoadedCount() == 1);
    CHECK(manager.IsLoaded(preparedDependency));
    CHECK(manager.FindLoadedHandle(dependency.GetAssetPath()) == preparedDependency);
    CHECK(manager.GetMutationRevision() != managerRevision);
    CHECK(
        liveLedger.GetKind() ==
        Ant::Asset::AssetAcquisitionLedgerKind::PathlessSceneDependencies);
    CHECK(liveLedger.GetScene() == nullptr);
    REQUIRE(liveLedger.GetDependencies().size() == 1);
    CHECK(liveLedger.GetDependencies()[0].m_Handle == preparedDependency);

    permitResult.m_Permit.CompleteAfterActivation();
    CHECK_FALSE(registry.IsMutationActive());
    CHECK_FALSE(permitResult.m_Permit.IsValid());
    CHECK_FALSE(manager.HasDeferredRetiredReleases());
    manager.DrainDeferredRetiredReleases();
    manager.RetireLedgerForTeardown(std::move(liveLedger));
    CHECK(liveLedger.IsEmpty());
    CHECK(manager.GetLoadedCount() == 0);
}

TEST_CASE(
    "Aborted pathless acquisition preserves twin next-handle state",
    "[Asset][Publication][Acquisition][Pathless][Abort]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-PathlessAbort");
    root.Write("Dependency.antmesh", "detached-mesh-payload");
    root.Write(
        "Dependency.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    const Ant::Asset::AssetReference dependency = MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Dependency.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { dependency };

    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "PathlessAbort",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetManager twin(registry, importer);
    Ant::Asset::AssetAcquisitionLedger liveLedger;
    const std::vector<std::byte> authoritative = BytesOf("current-v2-scene");

    auto preparation = manager.PreparePathlessSceneDependencyAcquisitionReplacement(
        {
            .m_AuthoritativeSceneContent = authoritative,
            .m_CurrentLedger = &liveLedger,
        });
    REQUIRE(preparation.HasValue());
    const Ant::Asset::AssetHandle prepared =
        preparation.GetValue().GetPreparedDependencies()[0].m_Handle;
    preparation.GetValue().Abort();
    CHECK_FALSE(preparation.GetValue().IsPrepared());
    CHECK(manager.GetLoadedCount() == 0);

    const Ant::Asset::AssetLoadResult actual = manager.Load(dependency);
    const Ant::Asset::AssetLoadResult expected = twin.Load(dependency);
    REQUIRE(actual.IsValid());
    REQUIRE(expected.IsValid());
    CHECK(actual.m_Handle == prepared);
    CHECK(actual.m_Handle == expected.m_Handle);
    CHECK(manager.GetLoadedCount() == twin.GetLoadedCount());
    REQUIRE(manager.Release(actual.m_Handle));
    REQUIRE(twin.Release(expected.m_Handle));
}

TEST_CASE(
    "Prepared empty acquisition replacement uses the same one-shot permit path",
    "[Asset][Publication][Acquisition][Empty]")
{
    Ant::Asset::AssetRegistry registry;
    Ant::Asset::AssetImporter importer;
    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetAcquisitionLedger liveLedger;

    auto preparation = manager.PrepareAcquisitionReplacement(
        Ant::Asset::AssetAcquisitionBatchRequest{
            .m_CurrentLedger = &liveLedger,
        });
    REQUIRE(preparation.HasValue());
    CHECK(
        preparation.GetValue().GetPreparedLedgerKind() ==
        Ant::Asset::AssetAcquisitionLedgerKind::Empty);

    auto permitResult = manager.AcquirePreparedAcquisitionCommitPermit(
        std::move(preparation.GetValue()));
    REQUIRE(permitResult.IsValid());
    permitResult.m_Permit.PublishLedgerReplacementAtCommitHook(liveLedger);
    permitResult.m_Permit.CompleteAfterActivation();
    CHECK(liveLedger.IsEmpty());
    CHECK(manager.GetLoadedCount() == 0);
}

TEST_CASE(
    "Acquisition ledger binding is lifetime-safe and keyed by publication provenance",
    "[Asset][Publication][Acquisition][LedgerLifetime]")
{
    Ant::Asset::AssetRegistry registry;
    Ant::Asset::AssetImporter importer;
    Ant::Asset::AssetManager manager(registry, importer);

    SECTION("null current ledger is the first-publication empty state")
    {
        auto preparation = manager.PrepareAcquisitionReplacement({});
        REQUIRE(preparation.HasValue());
        Ant::Asset::AssetAcquisitionLedger liveLedger;
        auto permit = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        REQUIRE(permit.IsValid());
        permit.m_Permit.PublishLedgerReplacementAtCommitHook(liveLedger);
        permit.m_Permit.CompleteAfterActivation();
        CHECK(liveLedger.IsEmpty());
    }

    SECTION("moving the captured ledger preserves its publication provenance")
    {
        Ant::Asset::AssetAcquisitionLedger original;
        auto initial = manager.PrepareAcquisitionReplacement({
            .m_CurrentLedger = &original,
        });
        REQUIRE(initial.HasValue());
        auto initialPermit = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(initial.GetValue()));
        REQUIRE(initialPermit.IsValid());
        initialPermit.m_Permit.PublishLedgerReplacementAtCommitHook(original);
        initialPermit.m_Permit.CompleteAfterActivation();

        auto preparation = manager.PrepareAcquisitionReplacement({
            .m_CurrentLedger = &original,
        });
        REQUIRE(preparation.HasValue());
        Ant::Asset::AssetAcquisitionLedger moved(std::move(original));
        auto permit = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        REQUIRE(permit.IsValid());
        permit.m_Permit.PublishLedgerReplacementAtCommitHook(moved);
        permit.m_Permit.CompleteAfterActivation();
        CHECK(moved.IsEmpty());
    }

    SECTION("destroyed and same-address-replaced ledger is rejected")
    {
        Ant::Asset::AssetAcquisitionLedger liveLedger;
        auto initial = manager.PrepareAcquisitionReplacement({
            .m_CurrentLedger = &liveLedger,
        });
        REQUIRE(initial.HasValue());
        auto initialPermit = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(initial.GetValue()));
        REQUIRE(initialPermit.IsValid());
        initialPermit.m_Permit.PublishLedgerReplacementAtCommitHook(liveLedger);
        initialPermit.m_Permit.CompleteAfterActivation();

        auto preparation = manager.PrepareAcquisitionReplacement({
            .m_CurrentLedger = &liveLedger,
        });
        REQUIRE(preparation.HasValue());
        liveLedger.~AssetAcquisitionLedger();
        new (&liveLedger) Ant::Asset::AssetAcquisitionLedger();

        Ant::Asset::AssetRegistry donorRegistry;
        Ant::Asset::AssetImporter donorImporter;
        Ant::Asset::AssetManager donorManager(donorRegistry, donorImporter);
        Ant::Asset::AssetAcquisitionLedger donorLedger;
        auto donorPreparation = donorManager.PrepareAcquisitionReplacement({
            .m_CurrentLedger = &donorLedger,
        });
        REQUIRE(donorPreparation.HasValue());
        auto donorPermit = donorManager.AcquirePreparedAcquisitionCommitPermit(
            std::move(donorPreparation.GetValue()));
        REQUIRE(donorPermit.IsValid());
        donorPermit.m_Permit.PublishLedgerReplacementAtCommitHook(donorLedger);
        donorPermit.m_Permit.CompleteAfterActivation();
        liveLedger = std::move(donorLedger);

        const auto permit = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        CHECK(
            permit.m_Status ==
            Ant::Asset::AssetStateCommitPermitStatus::WrongCurrentLedger);
        CHECK_FALSE(permit.m_Permit.IsValid());
        CHECK_FALSE(registry.IsMutationActive());
    }
}

TEST_CASE(
    "Acquisition commit permit releases its Registry lease on abort and destruction",
    "[Asset][Publication][Acquisition][RegistryLease]")
{
    Ant::Asset::AssetRegistry registry;
    Ant::Asset::AssetImporter importer;
    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetAcquisitionLedger liveLedger;

    SECTION("explicit abort releases once")
    {
        auto preparation = manager.PrepareAcquisitionReplacement(
            Ant::Asset::AssetAcquisitionBatchRequest{
                .m_CurrentLedger = &liveLedger,
            });
        REQUIRE(preparation.HasValue());
        auto permitResult = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        REQUIRE(permitResult.IsValid());
        REQUIRE(registry.IsMutationActive());

        permitResult.m_Permit.AbortBeforePublication();
        CHECK_FALSE(registry.IsMutationActive());
        CHECK_FALSE(permitResult.m_Permit.IsValid());
        permitResult.m_Permit.AbortBeforePublication();
        CHECK_FALSE(registry.IsMutationActive());
    }

    SECTION("permit destruction releases once")
    {
        {
            auto preparation = manager.PrepareAcquisitionReplacement(
                Ant::Asset::AssetAcquisitionBatchRequest{
                    .m_CurrentLedger = &liveLedger,
                });
            REQUIRE(preparation.HasValue());
            auto permitResult = manager.AcquirePreparedAcquisitionCommitPermit(
                std::move(preparation.GetValue()));
            REQUIRE(permitResult.IsValid());
            REQUIRE(registry.IsMutationActive());
        }
        CHECK_FALSE(registry.IsMutationActive());
    }
}

TEST_CASE(
    "Prepared acquisition cleanup destroys payloads while the Registry lease is held",
    "[Asset][Publication][Acquisition][RegistryLease][CleanupReentry]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-CleanupRegistryLease");
    root.Write("Existing.antmesh", "existing");
    root.Write(
        "Existing.antmeta",
        R"({"FileVersion":1,"Id":"22222222-3333-4444-5555-666666666666","Type":"StaticMesh"})");
    root.Write("Prepared.antmesh", "prepared");
    root.Write(
        "Prepared.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");

    const Ant::Asset::AssetReference preparedReference = MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Prepared.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    const Ant::Asset::AssetPath existingPath =
        ParseAssetPath("asset://Game/Existing.antmesh");
    auto sceneExtractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    sceneExtractor->m_Dependencies = { preparedReference };
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(
                        sceneExtractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "CleanupRegistryLease",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);

    PreparedCleanupRegistryProbe probe;
    probe.m_Registry = &registry;
    probe.m_ExpectedPath = preparedReference.GetAssetPath();
    probe.m_ExpectedRevision = registry.GetRevision();
    probe.m_ExpectedConfigurationRevision =
        registry.GetExtractorConfigurationRevision();
    auto registrationExtractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Texture);
    probe.m_RegistrationExtractor =
        Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(
            registrationExtractor);

    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [&probe](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh =
                request.m_Data.m_Path == probe.m_ExpectedPath
                ? Ant::SharedPtr<Ant::Asset::StaticMeshAsset>(
                      Ant::MakeShared<PreparedCleanupReentrantStaticMesh>(probe))
                : Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetLoadResult existing = manager.Load(existingPath);
    REQUIRE(existing.IsValid());
    Ant::Asset::AssetAcquisitionLedger ledger;
    auto preparation = manager.PreparePathlessSceneDependencyAcquisitionReplacement({
        .m_AuthoritativeSceneContent = BytesOf("prepared-cleanup"),
        .m_CurrentLedger = &ledger,
    });
    REQUIRE(preparation.HasValue());
    REQUIRE(preparation.GetValue().IsPrepared());
    REQUIRE(registry.IsMutationActive());

    SECTION("explicit abort")
    {
        preparation.GetValue().Abort();
        CHECK_FALSE(preparation.GetValue().IsPrepared());
    }

    SECTION("implicit destruction")
    {
        {
            Ant::Asset::PreparedAssetAcquisitionPublication doomed(
                std::move(preparation.GetValue()));
            REQUIRE(doomed.IsPrepared());
        }
    }

    SECTION("move overwrite")
    {
        Ant::Asset::AssetRegistry donorRegistry;
        Ant::Asset::AssetImporter donorImporter;
        Ant::Asset::AssetManager donorManager(donorRegistry, donorImporter);
        Ant::Asset::AssetAcquisitionLedger donorLedger;
        auto donor = donorManager.PrepareAcquisitionReplacement({
            .m_CurrentLedger = &donorLedger,
        });
        REQUIRE(donor.HasValue());
        preparation.GetValue() = std::move(donor.GetValue());
        CHECK(preparation.GetValue().IsPrepared());
        preparation.GetValue().Abort();
    }

    SECTION("wrong Manager permit acquisition")
    {
        Ant::Asset::AssetRegistry otherRegistry;
        Ant::Asset::AssetImporter otherImporter;
        Ant::Asset::AssetManager otherManager(otherRegistry, otherImporter);
        const auto permit = otherManager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        CHECK(
            permit.m_Status ==
            Ant::Asset::AssetStateCommitPermitStatus::WrongManager);
    }

    SECTION("stale Manager permit acquisition")
    {
        REQUIRE(manager.SetReferenceCountForTesting(existing.m_Handle, 2));
        const auto permit = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        CHECK(
            permit.m_Status ==
            Ant::Asset::AssetStateCommitPermitStatus::StaleManager);
    }

    REQUIRE(probe.m_bInvoked);
    CHECK(probe.m_bObservedMutationActive);
    CHECK(probe.m_bSnapshotReadable);
    CHECK(probe.m_bClearBlocked);
    CHECK(
        probe.m_RegistrationStatus ==
        Ant::Asset::AssetDependencyExtractorRegistrationStatus::RegistryBusy);
    CHECK_FALSE(registry.IsMutationActive());
    CHECK(registry.GetRevision() == probe.m_ExpectedRevision);
    CHECK(
        registry.GetExtractorConfigurationRevision() ==
        probe.m_ExpectedConfigurationRevision);
    CHECK(registry.FindByPath(probe.m_ExpectedPath) != nullptr);
    CHECK(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Texture,
                    probe.m_RegistrationExtractor)
            .IsRegistered());
}

TEST_CASE(
    "Recursive desired dependencies transfer old ledger ownership into the new graph",
    "[Asset][Publication][Acquisition][RecursiveTransfer]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-RecursiveTransfer");
    root.Write("Shared.anttex", "texture-source");
    root.Write(
        "Shared.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"Texture"})");
    root.Write("New.antmat", "material-source");
    root.Write(
        "New.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Material"})");

    const Ant::Asset::AssetReference textureReference = MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Shared.anttex",
        Ant::Asset::AssetType::Texture);
    const Ant::Asset::AssetReference materialReference = MakePersistentReference(
        "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee",
        "asset://Game/New.antmat",
        Ant::Asset::AssetType::Material);

    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "RecursiveTransfer",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);

    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::Texture,
        ".anttex",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Texture;
            loaded.m_Texture = Ant::MakeShared<Ant::Asset::TextureAsset>(
                1,
                1,
                Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
                4,
                std::vector<std::uint8_t>{ 255, 255, 255, 255 },
                "Shared");
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&textureReference](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Material;
            loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
                textureReference,
                Ant::Asset::AssetHandle{},
                "New");
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });

    const auto installOldTextureLedger =
        [&extractor](Ant::Asset::AssetManager& manager,
                     Ant::Asset::AssetAcquisitionLedger& ledger)
    {
        extractor->m_Dependencies = { MakePersistentReference(
            "11111111-2222-3333-4444-555555555555",
            "asset://Game/Shared.anttex",
            Ant::Asset::AssetType::Texture) };
        auto preparation = manager.PreparePathlessSceneDependencyAcquisitionReplacement({
            .m_AuthoritativeSceneContent = BytesOf("old-scene-generation"),
            .m_CurrentLedger = &ledger,
        });
        REQUIRE(preparation.HasValue());
        const Ant::Asset::AssetHandle textureHandle =
            preparation.GetValue().GetPreparedDependencies()[0].m_Handle;
        auto permitResult = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        REQUIRE(permitResult.IsValid());
        permitResult.m_Permit.PublishLedgerReplacementAtCommitHook(ledger);
        permitResult.m_Permit.CompleteAfterActivation();
        return textureHandle;
    };

    SECTION("publish and drain preserve the recursively transferred dependency")
    {
        Ant::Asset::AssetManager manager(registry, importer);
        Ant::Asset::AssetAcquisitionLedger ledger;
        const Ant::Asset::AssetHandle textureHandle =
            installOldTextureLedger(manager, ledger);
        REQUIRE(manager.GetReferenceCountForTesting(textureHandle) == 1);

        extractor->m_Dependencies = { materialReference };
        auto preparation = manager.PreparePathlessSceneDependencyAcquisitionReplacement({
            .m_AuthoritativeSceneContent = BytesOf("new-scene-generation"),
            .m_CurrentLedger = &ledger,
        });
        REQUIRE(preparation.HasValue());
        REQUIRE(preparation.GetValue().GetPreparedDependencies().size() == 1);
        const Ant::Asset::AssetHandle materialHandle =
            preparation.GetValue().GetPreparedDependencies()[0].m_Handle;

        auto permitResult = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        REQUIRE(permitResult.IsValid());
        permitResult.m_Permit.PublishLedgerReplacementAtCommitHook(ledger);
        permitResult.m_Permit.CompleteAfterActivation();
        manager.DrainDeferredRetiredReleases();

        REQUIRE(manager.IsLoaded(materialHandle));
        REQUIRE(manager.IsLoaded(textureHandle));
        CHECK(manager.GetReferenceCountForTesting(textureHandle) == 1);
        const auto material = manager.ResolveMaterial(materialHandle);
        REQUIRE(material != nullptr);
        CHECK(material->GetLoadedAlbedoTextureHandle() == textureHandle);
        REQUIRE(manager.ResolveTexture(textureHandle) != nullptr);

        manager.RetireLedgerForTeardown(std::move(ledger));
        CHECK_FALSE(manager.IsLoaded(materialHandle));
        CHECK_FALSE(manager.IsLoaded(textureHandle));
        CHECK(manager.GetLoadedCount() == 0);
    }

    SECTION("abort preserves exact twin next-handle state")
    {
        Ant::Asset::AssetManager manager(registry, importer);
        Ant::Asset::AssetManager twin(registry, importer);
        Ant::Asset::AssetAcquisitionLedger ledger;
        Ant::Asset::AssetAcquisitionLedger twinLedger;
        const Ant::Asset::AssetHandle textureHandle =
            installOldTextureLedger(manager, ledger);
        const Ant::Asset::AssetHandle twinTextureHandle =
            installOldTextureLedger(twin, twinLedger);
        REQUIRE(textureHandle == twinTextureHandle);

        extractor->m_Dependencies = { materialReference };
        auto preparation = manager.PreparePathlessSceneDependencyAcquisitionReplacement({
            .m_AuthoritativeSceneContent = BytesOf("aborted-new-generation"),
            .m_CurrentLedger = &ledger,
        });
        REQUIRE(preparation.HasValue());
        const Ant::Asset::AssetHandle preparedMaterial =
            preparation.GetValue().GetPreparedDependencies()[0].m_Handle;
        preparation.GetValue().Abort();

        const Ant::Asset::AssetLoadResult actual = manager.Load(materialReference);
        const Ant::Asset::AssetLoadResult expected = twin.Load(materialReference);
        REQUIRE(actual.IsValid());
        REQUIRE(expected.IsValid());
        CHECK(actual.m_Handle == preparedMaterial);
        CHECK(actual.m_Handle == expected.m_Handle);
        REQUIRE(manager.Release(actual.m_Handle));
        REQUIRE(twin.Release(expected.m_Handle));
        manager.RetireLedgerForTeardown(std::move(ledger));
        twin.RetireLedgerForTeardown(std::move(twinLedger));
        CHECK(manager.GetLoadedCount() == 0);
        CHECK(twin.GetLoadedCount() == 0);
    }
}

TEST_CASE(
    "Deferred retirement preserves authored ledger release order",
    "[Asset][Publication][Acquisition][DeferredOrder]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-DeferredOrder");
    root.Write("First.antmesh", "first");
    root.Write(
        "First.antmeta",
        R"({"FileVersion":1,"Id":"ffffffff-eeee-dddd-cccc-bbbbbbbbbbbb","Type":"StaticMesh"})");
    root.Write("Second.antmesh", "second");
    root.Write(
        "Second.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    root.Write("Fresh.antmesh", "fresh");
    root.Write(
        "Fresh.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"StaticMesh"})");

    const Ant::Asset::AssetReference first = MakePersistentReference(
        "ffffffff-eeee-dddd-cccc-bbbbbbbbbbbb",
        "asset://Game/First.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    const Ant::Asset::AssetReference second = MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Second.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    const Ant::Asset::AssetReference fresh = MakePersistentReference(
        "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee",
        "asset://Game/Fresh.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { first, second };
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "DeferredOrder",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });

    const auto installLedger = [&extractor](
                                   Ant::Asset::AssetManager& manager,
                                   Ant::Asset::AssetAcquisitionLedger& ledger)
    {
        auto preparation = manager.PreparePathlessSceneDependencyAcquisitionReplacement({
            .m_AuthoritativeSceneContent = BytesOf("authored-order"),
            .m_CurrentLedger = &ledger,
        });
        REQUIRE(preparation.HasValue());
        REQUIRE(preparation.GetValue().GetPreparedDependencies().size() == 2);
        auto permit = manager.AcquirePreparedAcquisitionCommitPermit(
            std::move(preparation.GetValue()));
        REQUIRE(permit.IsValid());
        permit.m_Permit.PublishLedgerReplacementAtCommitHook(ledger);
        permit.m_Permit.CompleteAfterActivation();
    };

    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetManager twin(registry, importer);
    Ant::Asset::AssetAcquisitionLedger ledger;
    Ant::Asset::AssetAcquisitionLedger twinLedger;
    installLedger(manager, ledger);
    installLedger(twin, twinLedger);
    REQUIRE(ledger.GetDependencies()[0].m_Reference == first);
    REQUIRE(ledger.GetDependencies()[1].m_Reference == second);

    auto empty = manager.PrepareAcquisitionReplacement({
        .m_CurrentLedger = &ledger,
    });
    REQUIRE(empty.HasValue());
    auto permit = manager.AcquirePreparedAcquisitionCommitPermit(
        std::move(empty.GetValue()));
    REQUIRE(permit.IsValid());
    permit.m_Permit.PublishLedgerReplacementAtCommitHook(ledger);
    permit.m_Permit.CompleteAfterActivation();
    REQUIRE(manager.HasDeferredRetiredReleases());
    manager.DrainDeferredRetiredReleases();
    twin.RetireLedgerForTeardown(std::move(twinLedger));

    const Ant::Asset::AssetLoadResult actual = manager.Load(fresh);
    const Ant::Asset::AssetLoadResult expected = twin.Load(fresh);
    REQUIRE(actual.IsValid());
    REQUIRE(expected.IsValid());
    CHECK(actual.m_Handle == expected.m_Handle);
    REQUIRE(manager.Release(actual.m_Handle));
    REQUIRE(twin.Release(expected.m_Handle));
}

TEST_CASE(
    "Deferred retirement drain is a fail-closed destruction phase",
    "[Asset][Publication][Acquisition][DeferredDrain]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-DeferredDrain");
    root.Write("Retained.antmesh", "retained");
    root.Write(
        "Retained.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    root.Write("Retired.antmesh", "retired");
    root.Write(
        "Retired.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"StaticMesh"})");
    const Ant::Asset::AssetPath retainedPath =
        ParseAssetPath("asset://Game/Retained.antmesh");
    const Ant::Asset::AssetReference retired = MakePersistentReference(
        "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee",
        "asset://Game/Retired.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { retired };
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "DeferredDrain",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);

    DeferredDrainReentryProbe probe;
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [&probe, &retired](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh =
                request.m_Data.m_Path == retired.GetAssetPath()
                ? Ant::SharedPtr<Ant::Asset::StaticMeshAsset>(
                      Ant::MakeShared<DeferredDrainReentrantStaticMesh>(probe))
                : Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    probe.m_Manager = &manager;
    probe.m_Registry = &registry;
    probe.m_Importer = &importer;
    probe.m_RetainedPath = retainedPath;
    const Ant::Asset::AssetLoadResult retained = manager.Load(retainedPath);
    REQUIRE(retained.IsValid());
    probe.m_RetainedHandle = retained.m_Handle;

    Ant::Asset::AssetAcquisitionLedger ledger;
    auto populated = manager.PreparePathlessSceneDependencyAcquisitionReplacement({
        .m_AuthoritativeSceneContent = BytesOf("deferred-drain"),
        .m_CurrentLedger = &ledger,
    });
    REQUIRE(populated.HasValue());
    REQUIRE(populated.GetValue().GetPreparedDependencies().size() == 1);
    probe.m_SelfHandle =
        populated.GetValue().GetPreparedDependencies()[0].m_Handle;
    auto populatedPermit = manager.AcquirePreparedAcquisitionCommitPermit(
        std::move(populated.GetValue()));
    REQUIRE(populatedPermit.IsValid());
    populatedPermit.m_Permit.PublishLedgerReplacementAtCommitHook(ledger);
    populatedPermit.m_Permit.CompleteAfterActivation();

    auto empty = manager.PrepareAcquisitionReplacement({
        .m_CurrentLedger = &ledger,
    });
    REQUIRE(empty.HasValue());
    auto emptyPermit = manager.AcquirePreparedAcquisitionCommitPermit(
        std::move(empty.GetValue()));
    REQUIRE(emptyPermit.IsValid());
    emptyPermit.m_Permit.PublishLedgerReplacementAtCommitHook(ledger);
    emptyPermit.m_Permit.CompleteAfterActivation();
    REQUIRE(manager.HasDeferredRetiredReleases());

    manager.DrainDeferredRetiredReleases();

    REQUIRE(probe.m_bInvoked);
    CHECK(probe.m_LoadedCount == 0);
    CHECK(probe.m_PathCacheCount == 0);
    CHECK(probe.m_IdCacheCount == 0);
    CHECK(probe.m_RetainedReferenceCount == 0);
    CHECK_FALSE(probe.m_bRetainedLoaded);
    CHECK_FALSE(probe.m_bRetainedResolved);
    CHECK_FALSE(probe.m_bFoundRetained);
    CHECK_FALSE(probe.m_bReferenceVisible);
    CHECK_FALSE(probe.m_bDeferredVisible);
    CHECK_FALSE(probe.m_Load.IsValid());
    CHECK_FALSE(probe.m_bReleaseSucceeded);
    CHECK(manager.IsLoaded(retained.m_Handle));
    CHECK(manager.ResolveStaticMesh(retained.m_Handle) != nullptr);
    CHECK(manager.GetLoadedCount() == 1);
    REQUIRE(manager.Release(retained.m_Handle));
}

TEST_CASE(
    "Compatible paired rebind preserves handles and payloads across path rename",
    "[Asset][Publication][Rebind]")
{
    ScopedAssetPublicationRoot originalRoot("AntAssetPublication-RebindOriginal");
    originalRoot.Write("Old.antmesh", "old-source");
    originalRoot.Write(
        "Old.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    ScopedAssetPublicationRoot candidateRoot("AntAssetPublication-RebindCandidate");
    candidateRoot.Write("New.antmesh", "new-source");
    candidateRoot.Write(
        "New.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");

    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.ScanContentRoots(
                    "Original",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = originalRoot.GetPath() },
                    })
            .m_bPublished);
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath oldPath =
        ParseAssetPath("asset://Game/Old.antmesh");
    const Ant::Asset::AssetPath newPath =
        ParseAssetPath("asset://Game/New.antmesh");
    const Ant::Asset::AssetLoadResult loaded = manager.Load(oldPath);
    REQUIRE(loaded.IsValid());
    const auto payload = manager.ResolveStaticMesh(loaded.m_Handle);
    REQUIRE(payload != nullptr);
    const std::uint64_t managerRevision = manager.GetMutationRevision();

    auto registryPreparation = registry.PrepareContentRoots(
        "Candidate",
        std::vector<Ant::Asset::AssetContentRoot>{
            { .m_Name = "Game", .m_Path = candidateRoot.GetPath() },
        });
    REQUIRE(registryPreparation.HasValue());
    auto managerPreparation = manager.PrepareCompatibleRebind(
        registryPreparation.GetValue());
    REQUIRE(managerPreparation.HasValue());
    CHECK(managerPreparation.GetValue().IsPrepared());
    CHECK_FALSE(
        managerPreparation.GetValue().HasPreparedAcquisitionReplacement());
    CHECK(
        registry.PublishPreparedPublication(
            std::move(registryPreparation.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::PairedManagerPublicationRequired);
    CHECK(manager.FindLoadedHandle(oldPath) == loaded.m_Handle);
    CHECK_FALSE(manager.FindLoadedHandle(newPath).IsValid());
    CHECK(registry.FindByPath(oldPath) != nullptr);
    CHECK(registry.FindByPath(newPath) == nullptr);

    auto permitResult = manager.AcquirePreparedRebindCommitPermit(
        registry,
        std::move(registryPreparation.GetValue()),
        std::move(managerPreparation.GetValue()));
    REQUIRE(permitResult.IsValid());
    REQUIRE(registry.IsMutationActive());
    CHECK_FALSE(registryPreparation.GetValue().IsPrepared());
    CHECK_FALSE(managerPreparation.GetValue().IsPrepared());
    CHECK_FALSE(permitResult.m_Permit.HasLedgerReplacement());

    const std::uint64_t lockedRegistryRevision = registry.GetRevision();
    registry.Clear();
    CHECK(registry.GetRevision() == lockedRegistryRevision);
    CHECK(registry.FindByPath(oldPath) != nullptr);
    CHECK(registry.FindByPath(newPath) == nullptr);

    permitResult.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
    CHECK(registry.IsMutationActive());
    CHECK(manager.FindLoadedHandle(oldPath) == Ant::Asset::AssetHandle{});
    CHECK(manager.FindLoadedHandle(newPath) == loaded.m_Handle);
    CHECK(manager.ResolveStaticMesh(loaded.m_Handle) == payload);
    CHECK(registry.FindByPath(oldPath) == nullptr);
    REQUIRE(registry.FindByPath(newPath) != nullptr);
    CHECK(manager.GetMutationRevision() != managerRevision);
    permitResult.m_Permit.CompleteAfterActivation();
    CHECK_FALSE(registry.IsMutationActive());
    REQUIRE(manager.Release(loaded.m_Handle));
}

TEST_CASE(
    "Compatible rebind preserves a transient asset with the same path and type",
    "[Asset][Publication][Rebind][Transient]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-TransientRebind");
    root.Write("Legacy.antmesh", "legacy-source");
    const std::vector<Ant::Asset::AssetContentRoot> roots{
        { .m_Name = "Game", .m_Path = root.GetPath() },
    };

    Ant::Asset::AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots("TransientOriginal", roots).m_bPublished);
    const Ant::Asset::AssetPath path =
        ParseAssetPath("asset://Game/Legacy.antmesh");
    const Ant::Asset::AssetData* original = registry.FindByPath(path);
    REQUIRE(original != nullptr);
    REQUIRE_FALSE(original->m_Id.IsPersistent());

    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetLoadResult loaded = manager.Load(path);
    REQUIRE(loaded.IsValid());
    const auto payload = manager.ResolveStaticMesh(loaded.m_Handle);
    REQUIRE(payload != nullptr);
    REQUIRE(manager.GetIdCacheEntryCountForTesting() == 0);

    auto registryPreparation =
        registry.PrepareContentRoots("TransientCandidate", roots);
    REQUIRE(registryPreparation.HasValue());
    auto rebind = manager.PrepareCompatibleRebind(registryPreparation.GetValue());
    REQUIRE(rebind.HasValue());
    auto permit = manager.AcquirePreparedRebindCommitPermit(
        registry,
        std::move(registryPreparation.GetValue()),
        std::move(rebind.GetValue()));
    REQUIRE(permit.IsValid());
    permit.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
    permit.m_Permit.CompleteAfterActivation();

    CHECK(manager.FindLoadedHandle(path) == loaded.m_Handle);
    CHECK(manager.ResolveStaticMesh(loaded.m_Handle) == payload);
    CHECK(manager.GetIdCacheEntryCountForTesting() == 0);
    REQUIRE(manager.Release(loaded.m_Handle));
}

TEST_CASE(
    "Paired Registry and Manager tokens detach safely across independent lifetimes and moves",
    "[Asset][Publication][Rebind][PairLifetime]")
{
    ScopedAssetPublicationRoot candidateRoot("AntAssetPublication-PairLifetime");
    candidateRoot.Write("Candidate.antmesh", "candidate-source");
    candidateRoot.Write(
        "Candidate.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");

    const auto prepareRegistry = [&candidateRoot](Ant::Asset::AssetRegistry& registry)
    {
        return registry.PrepareContentRoots(
            "Candidate",
            std::vector<Ant::Asset::AssetContentRoot>{
                { .m_Name = "Game", .m_Path = candidateRoot.GetPath() },
            });
    };

    Ant::Asset::AssetRegistry registry;
    Ant::Asset::AssetImporter importer;
    Ant::Asset::AssetManager manager(registry, importer);

    SECTION("Registry token destruction invalidates a surviving Manager plan")
    {
        std::optional<Ant::Asset::PreparedAssetManagerRebind> survivingPlan;
        {
            auto registryPreparation = prepareRegistry(registry);
            REQUIRE(registryPreparation.HasValue());
            auto managerPreparation = manager.PrepareCompatibleRebind(
                registryPreparation.GetValue());
            REQUIRE(managerPreparation.HasValue());
            survivingPlan.emplace(std::move(managerPreparation.GetValue()));
            REQUIRE(survivingPlan->IsPrepared());
        }
        REQUIRE(survivingPlan.has_value());
        CHECK_FALSE(survivingPlan->IsPrepared());
        survivingPlan.reset();
    }

    SECTION("Registry token overwrite detaches its prior plan and self-move is inert")
    {
        auto firstRegistryPreparation = prepareRegistry(registry);
        REQUIRE(firstRegistryPreparation.HasValue());
        auto firstManagerPreparation = manager.PrepareCompatibleRebind(
            firstRegistryPreparation.GetValue());
        REQUIRE(firstManagerPreparation.HasValue());

        auto replacementRegistryPreparation = prepareRegistry(registry);
        REQUIRE(replacementRegistryPreparation.HasValue());
        firstRegistryPreparation.GetValue() =
            std::move(replacementRegistryPreparation.GetValue());

        CHECK_FALSE(firstManagerPreparation.GetValue().IsPrepared());
        REQUIRE(firstRegistryPreparation.GetValue().IsPrepared());
        firstRegistryPreparation.GetValue() =
            std::move(firstRegistryPreparation.GetValue());
        CHECK(firstRegistryPreparation.GetValue().IsPrepared());
    }

    SECTION("Manager plan destruction unpairs a surviving Registry token")
    {
        auto registryPreparation = prepareRegistry(registry);
        REQUIRE(registryPreparation.HasValue());
        {
            auto managerPreparation = manager.PrepareCompatibleRebind(
                registryPreparation.GetValue());
            REQUIRE(managerPreparation.HasValue());
            REQUIRE(managerPreparation.GetValue().IsPrepared());
        }
        REQUIRE(registryPreparation.GetValue().IsPrepared());
        auto replacementPlan = manager.PrepareCompatibleRebind(
            registryPreparation.GetValue());
        REQUIRE(replacementPlan.HasValue());
    }

    SECTION("move construction and self-move preserve one pair until permit abort")
    {
        auto registryPreparation = prepareRegistry(registry);
        REQUIRE(registryPreparation.HasValue());
        auto managerPreparation = manager.PrepareCompatibleRebind(
            registryPreparation.GetValue());
        REQUIRE(managerPreparation.HasValue());

        Ant::Asset::PreparedAssetRegistryPublication movedRegistry(
            std::move(registryPreparation.GetValue()));
        Ant::Asset::PreparedAssetManagerRebind movedManager(
            std::move(managerPreparation.GetValue()));
        REQUIRE(movedRegistry.IsPrepared());
        REQUIRE(movedManager.IsPrepared());
        movedRegistry = std::move(movedRegistry);
        movedManager = std::move(movedManager);
        REQUIRE(movedRegistry.IsPrepared());
        REQUIRE(movedManager.IsPrepared());

        CHECK(
            registry.PublishPreparedPublication(std::move(movedRegistry)) ==
            Ant::Asset::AssetRegistryPublishStatus::PairedManagerPublicationRequired);
        auto permitResult = manager.AcquirePreparedRebindCommitPermit(
            registry,
            std::move(movedRegistry),
            std::move(movedManager));
        REQUIRE(permitResult.IsValid());
        REQUIRE(registry.IsMutationActive());
        permitResult.m_Permit.AbortBeforePublication();
        CHECK_FALSE(registry.IsMutationActive());
        CHECK_FALSE(permitResult.m_Permit.IsValid());
    }

    SECTION("Manager plan overwrite unpairs only the overwritten pair")
    {
        auto registryA = prepareRegistry(registry);
        auto registryB = prepareRegistry(registry);
        REQUIRE(registryA.HasValue());
        REQUIRE(registryB.HasValue());
        auto managerA = manager.PrepareCompatibleRebind(registryA.GetValue());
        auto managerB = manager.PrepareCompatibleRebind(registryB.GetValue());
        REQUIRE(managerA.HasValue());
        REQUIRE(managerB.HasValue());

        managerA.GetValue() = std::move(managerB.GetValue());
        auto repairedA = manager.PrepareCompatibleRebind(registryA.GetValue());
        REQUIRE(repairedA.HasValue());
        CHECK(
            registry.PublishPreparedPublication(std::move(registryB.GetValue())) ==
            Ant::Asset::AssetRegistryPublishStatus::PairedManagerPublicationRequired);
    }
}

TEST_CASE(
    "A failed Load that retires a HandleTable generation stales a prepared rebind",
    "[Asset][Publication][Rebind][FailedLoadRevision]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-FailedLoadRevision");
    root.Write("Dependency.antmesh", "mesh");
    root.Write(
        "Dependency.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    root.Write("Broken.antmat", "material");
    root.Write(
        "Broken.antmeta",
        R"({"FileVersion":1,"Id":"22222222-3333-4444-5555-666666666666","Type":"Material"})");
    const std::vector<Ant::Asset::AssetContentRoot> roots{
        { .m_Name = "Game", .m_Path = root.GetPath() },
    };

    Ant::Asset::AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots("FailedLoadRevision", roots).m_bPublished);
    const Ant::Asset::AssetReference dependency = MakePersistentReference(
        "11111111-2222-3333-4444-555555555555",
        "asset://Game/Dependency.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    const Ant::Asset::AssetPath brokenPath =
        ParseAssetPath("asset://Game/Broken.antmat");

    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&dependency](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Material;
            loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
                dependency,
                Ant::Asset::AssetHandle{},
                "wrong-type dependency");
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });

    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetManager twin(registry, importer);
    auto registryPreparation =
        registry.PrepareContentRoots("FailedLoadCandidate", roots);
    REQUIRE(registryPreparation.HasValue());
    auto rebindPreparation = manager.PrepareCompatibleRebind(
        registryPreparation.GetValue());
    REQUIRE(rebindPreparation.HasValue());
    const std::uint64_t capturedManagerRevision = manager.GetMutationRevision();

    const Ant::Asset::AssetLoadResult failed = manager.Load(brokenPath);
    const Ant::Asset::AssetLoadResult twinFailed = twin.Load(brokenPath);
    REQUIRE_FALSE(failed.IsValid());
    REQUIRE_FALSE(twinFailed.IsValid());
    CHECK(manager.GetLoadedCount() == 0);
    CHECK(twin.GetLoadedCount() == 0);
    REQUIRE(manager.GetMutationRevision() != capturedManagerRevision);

    auto permit = manager.AcquirePreparedRebindCommitPermit(
        registry,
        std::move(registryPreparation.GetValue()),
        std::move(rebindPreparation.GetValue()));
    CHECK(permit.m_Status == Ant::Asset::AssetStateCommitPermitStatus::StaleManager);
    CHECK_FALSE(permit.m_Permit.IsValid());
    CHECK_FALSE(registry.IsMutationActive());

    const Ant::Asset::AssetLoadResult actualNext = manager.Load(dependency);
    const Ant::Asset::AssetLoadResult expectedNext = twin.Load(dependency);
    REQUIRE(actualNext.IsValid());
    REQUIRE(expectedNext.IsValid());
    CHECK(actualNext.m_Handle == expectedNext.m_Handle);
    REQUIRE(manager.Release(actualNext.m_Handle));
    REQUIRE(twin.Release(expectedNext.m_Handle));
}

TEST_CASE(
    "Asset dependency extractor registration is owning unique and revisioned",
    "[Asset][Publication][Registry][Extractor]")
{
    Ant::Asset::AssetRegistry registry;
    const std::uint64_t snapshotRevision = registry.GetRevision();
    const std::uint64_t configurationRevision =
        registry.GetExtractorConfigurationRevision();

    auto nullResult = registry.RegisterDependencyExtractor(
        Ant::Asset::AssetType::Scene,
        {});
    CHECK(
        nullResult.m_Status ==
        Ant::Asset::AssetDependencyExtractorRegistrationStatus::NullExtractor);
    CHECK(registry.GetExtractorConfigurationRevision() == configurationRevision);

    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor> sharedExtractor = extractor;
    auto unknownResult = registry.RegisterDependencyExtractor(
        Ant::Asset::AssetType::Unknown,
        sharedExtractor);
    CHECK(
        unknownResult.m_Status ==
        Ant::Asset::AssetDependencyExtractorRegistrationStatus::UnknownAssetType);

    auto conflictResult = registry.RegisterDependencyExtractor(
        Ant::Asset::AssetType::Material,
        sharedExtractor);
    CHECK(
        conflictResult.m_Status ==
        Ant::Asset::AssetDependencyExtractorRegistrationStatus::TypeConflict);

    auto registered = registry.RegisterDependencyExtractor(
        Ant::Asset::AssetType::Scene,
        sharedExtractor);
    REQUIRE(registered.IsRegistered());
    const std::uint64_t registeredRevision =
        registry.GetExtractorConfigurationRevision();
    CHECK(registeredRevision != 0);
    CHECK(registeredRevision != configurationRevision);
    CHECK(registry.GetRevision() == snapshotRevision);

    auto duplicate = registry.RegisterDependencyExtractor(
        Ant::Asset::AssetType::Scene,
        std::move(sharedExtractor));
    CHECK(
        duplicate.m_Status ==
        Ant::Asset::AssetDependencyExtractorRegistrationStatus::DuplicateAssetType);
    CHECK(registry.GetExtractorConfigurationRevision() == registeredRevision);

    registry.Clear();
    CHECK(registry.GetRevision() != snapshotRevision);
    CHECK(registry.GetExtractorConfigurationRevision() == registeredRevision);
    CHECK(extractor.GetStrongCountForTesting() >= 2);
}

TEST_CASE(
    "Prepared content-root publication uses authoritative bytes and replaces sidecar dependencies",
    "[Asset][Publication][Registry][Prepare]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-Prepare");
    const std::string sceneContent = "authoritative-scene-content\n";
    root.Write("Scenes/Prepared.antscene", sceneContent);
    root.Write(
        "Scenes/Prepared.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Scene","Dependencies":[{"Id":"11111111-2222-3333-4444-555555555555","Path":"asset://Game/Stale.antmesh","Type":"StaticMesh"}]})");

    const Ant::Asset::AssetReference extractedDependency = MakePersistentReference(
        "22222222-3333-4444-5555-666666666666",
        "asset://Game/Fresh.antmesh",
        Ant::Asset::AssetType::StaticMesh);
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { extractedDependency };

    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    const std::uint64_t snapshotRevision = registry.GetRevision();

    auto preparation = registry.PrepareContentRoots(
        "PreparedProject",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });

    REQUIRE(preparation.HasValue());
    auto& token = preparation.GetValue();
    REQUIRE(token.IsPrepared());
    CHECK(registry.EnumerateAssets().empty());
    CHECK(registry.GetRevision() == snapshotRevision);
    CHECK(extractor->m_CallCount == 1);
    CHECK(extractor->m_LastData.m_Id ==
        ParseAssetId("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"));
    CHECK(extractor->m_LastData.m_Path ==
        ParseAssetPath("asset://Game/Scenes/Prepared.antscene"));
    CHECK(extractor->m_LastData.m_Type == Ant::Asset::AssetType::Scene);
    CHECK(extractor->m_LastContent == BytesOf(sceneContent));
    CHECK(
        extractor->m_LastRootKind ==
        Ant::Asset::AssetDependencyExtractionRootKind::RegisteredAsset);

    const std::uint64_t preparedRevision = token.GetPublishedRevision();
    CHECK(preparedRevision != 0);
    CHECK(
        registry.PublishPreparedPublication(std::move(token)) ==
        Ant::Asset::AssetRegistryPublishStatus::Published);
    CHECK_FALSE(token.IsPrepared());
    CHECK(registry.GetRevision() == preparedRevision);

    const Ant::Asset::AssetData* published = registry.FindByPath(
        ParseAssetPath("asset://Game/Scenes/Prepared.antscene"));
    REQUIRE(published != nullptr);
    REQUIRE(published->m_Dependencies.size() == 1);
    CHECK(published->m_Dependencies[0] == extractedDependency);
    CHECK(
        registry.PublishPreparedPublication(std::move(token)) ==
        Ant::Asset::AssetRegistryPublishStatus::InvalidOrConsumedToken);
}

TEST_CASE(
    "Dependency extractor exceptions and Registry reentry roll back preparation",
    "[Asset][Publication][Registry][Rollback]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-Rollback");
    root.Write("Scene.antscene", "broken-or-valid-is-controlled-by-the-fake");
    root.Write(
        "Scene.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Scene"})");

    Ant::Asset::AssetRegistry registry;
    auto baseline = registry.ScanContentRoots(
        "Baseline",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(baseline.m_bPublished);
    const std::vector<Ant::Asset::AssetData> baselineAssets = registry.EnumerateAssets();
    const std::uint64_t baselineRevision = registry.GetRevision();

    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    const std::uint64_t configurationRevision =
        registry.GetExtractorConfigurationRevision();

    extractor->m_bThrow = true;
    auto throwing = registry.PrepareContentRoots(
        "Throwing",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE_FALSE(throwing.HasValue());
    CHECK(
        throwing.GetError().m_Code ==
        Ant::Asset::AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
    CHECK(registry.GetRevision() == baselineRevision);
    CHECK(registry.GetExtractorConfigurationRevision() == configurationRevision);
    CHECK(registry.EnumerateAssets().front().m_Id == baselineAssets.front().m_Id);
    CHECK_FALSE(registry.IsMutationActive());

    extractor->m_bThrow = false;
    extractor->m_RegistryToClear = &registry;
    auto reentrant = registry.PrepareContentRoots(
        "Reentrant",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE_FALSE(reentrant.HasValue());
    CHECK(
        reentrant.GetError().m_Code ==
        Ant::Asset::AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
    CHECK(registry.GetRevision() == baselineRevision);
    CHECK(registry.GetExtractorConfigurationRevision() == configurationRevision);
    CHECK(registry.EnumerateAssets().front().m_Id == baselineAssets.front().m_Id);
    CHECK_FALSE(registry.IsMutationActive());

    extractor->m_RegistryToClear = nullptr;
    auto retry = registry.PrepareContentRoots(
        "Retry",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(retry.HasValue());
}

TEST_CASE(
    "Additive Registry preparation owns authoritative bytes and remains non-publishing",
    "[Asset][Publication][Registry][Additive]")
{
    Ant::Asset::AssetRegistry registry;
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());

    Ant::Asset::AssetData entry;
    entry.m_Id = ParseAssetId("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");
    entry.m_Path = ParseAssetPath("asset://Game/NewScene.antscene");
    entry.m_Type = Ant::Asset::AssetType::Scene;
    entry.m_SourceFile = "not-yet-created/NewScene.antscene";
    entry.m_DisplayName = "NewScene";
    entry.m_bHasPersistentMetadata = true;

    std::vector<std::byte> authoritative = BytesOf("one-owned-generation");
    auto missingBytes = registry.PrepareAdditivePublication(entry, {});
    REQUIRE_FALSE(missingBytes.HasValue());
    CHECK(
        missingBytes.GetError().m_Code ==
        Ant::Asset::AssetRegistryPrepareErrorCode::MissingAuthoritativeContent);

    auto preparation = registry.PrepareAdditivePublication(entry, authoritative);
    REQUIRE(preparation.HasValue());
    CHECK(registry.EnumerateAssets().empty());
    CHECK(extractor->m_CallCount == 1);
    CHECK(extractor->m_LastContent == authoritative);

    std::fill(authoritative.begin(), authoritative.end(), std::byte{ 0 });
    CHECK(extractor->m_LastContent != authoritative);
    CHECK(
        registry.PublishPreparedPublication(std::move(preparation.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::Published);
    REQUIRE(registry.FindById(entry.m_Id) != nullptr);

    Ant::Asset::AssetData duplicateIdEntry = entry;
    duplicateIdEntry.m_Path = ParseAssetPath("asset://Game/RenamedScene.antscene");
    duplicateIdEntry.m_SourceFile = "not-yet-created/RenamedScene.antscene";
    auto duplicate =
        registry.PrepareAdditivePublication(std::move(duplicateIdEntry), BytesOf("second"));
    REQUIRE_FALSE(duplicate.HasValue());
    CHECK(
        duplicate.GetError().m_Code ==
        Ant::Asset::AssetRegistryPrepareErrorCode::DuplicatePersistentId);
}

TEST_CASE(
    "Registry preparation rejects invalid dependencies returned by an extractor",
    "[Asset][Publication][Registry][InvalidDependency]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-InvalidDependency");
    root.Write("Scene.antscene", "authoritative-scene-content\n");
    root.Write(
        "Scene.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Scene"})");

    Ant::Asset::AssetRegistry registry;
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    extractor->m_Dependencies = { Ant::Asset::AssetReference("bogus") };
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());

    const std::uint64_t snapshotRevision = registry.GetRevision();
    const std::uint64_t configurationRevision =
        registry.GetExtractorConfigurationRevision();
    const auto legacy = registry.ScanContentRoots(
        "InvalidDependencyLegacy",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE_FALSE(legacy.m_bPublished);
    CHECK(registry.GetRevision() == snapshotRevision);
    CHECK(registry.GetExtractorConfigurationRevision() == configurationRevision);
    CHECK(registry.EnumerateAssets().empty());

    auto full = registry.PrepareContentRoots(
        "InvalidDependency",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE_FALSE(full.HasValue());
    CHECK(
        full.GetError().m_Code ==
        Ant::Asset::AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
    CHECK(registry.GetRevision() == snapshotRevision);
    CHECK(registry.GetExtractorConfigurationRevision() == configurationRevision);
    CHECK(registry.EnumerateAssets().empty());

    Ant::Asset::AssetData additiveEntry;
    additiveEntry.m_Id = ParseAssetId("bbbbbbbb-cccc-dddd-eeee-ffffffffffff");
    additiveEntry.m_Path = ParseAssetPath("asset://Game/Additive.antscene");
    additiveEntry.m_Type = Ant::Asset::AssetType::Scene;
    additiveEntry.m_SourceFile = "not-yet-created/Additive.antscene";
    additiveEntry.m_bHasPersistentMetadata = true;

    auto additive = registry.PrepareAdditivePublication(
        std::move(additiveEntry),
        BytesOf("authoritative-additive-content"));
    REQUIRE_FALSE(additive.HasValue());
    CHECK(
        additive.GetError().m_Code ==
        Ant::Asset::AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
    CHECK(registry.GetRevision() == snapshotRevision);
    CHECK(registry.GetExtractorConfigurationRevision() == configurationRevision);
    CHECK(registry.EnumerateAssets().empty());
}

TEST_CASE(
    "Registry preparation reports structured failures independently of diagnostic order",
    "[Asset][Publication][Registry][StructuredFailure]")
{
    SECTION("a warning before a duplicate diagnostic still reports DuplicatePath")
    {
        ScopedAssetPublicationRoot first("AntAssetPublication-DuplicateWarningA");
        ScopedAssetPublicationRoot second("AntAssetPublication-DuplicateWarningB");
        first.Write("Duplicate.antmesh", "first");
        second.Write("Duplicate.antmesh", "second");
        const std::vector<Ant::Asset::AssetContentRoot> roots{
            { .m_Name = "Game", .m_Path = first.GetPath() },
            { .m_Name = "Game", .m_Path = second.GetPath() },
        };

        Ant::Asset::AssetRegistry registry;
        const auto legacy = registry.ScanContentRoots("DuplicateWarningLegacy", roots);
        REQUIRE_FALSE(legacy.m_bPublished);
        CHECK(
            legacy.m_FailureCode ==
            Ant::Asset::AssetRegistryPrepareErrorCode::DuplicatePath);
        REQUIRE_FALSE(legacy.m_Diagnostics.empty());
        CHECK(
            legacy.m_Diagnostics.front().m_Severity ==
            Ant::Asset::AssetDiagnosticSeverity::Warning);

        auto preparation = registry.PrepareContentRoots("DuplicateWarning", roots);
        REQUIRE_FALSE(preparation.HasValue());
        CHECK(
            preparation.GetError().m_Code ==
            Ant::Asset::AssetRegistryPrepareErrorCode::DuplicatePath);
    }

    SECTION("authoritative source open failure reports DependencyOpenFailure")
    {
        ScopedAssetPublicationRoot root("AntAssetPublication-DependencyOpen");
        root.Write("Scene.antscene", "scene");
        root.Write(
            "Scene.antmeta",
            R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Scene"})");
        const std::filesystem::path scenePath = root.GetPath() / "Scene.antscene";
        bool removedSource = false;
        Ant::Asset::AssetRegistry registry(
            {},
            [&removedSource, &scenePath](
                Ant::Asset::AssetRegistry::ScanOperation operation,
                const std::filesystem::path&)
            {
                if (!removedSource &&
                    operation ==
                        Ant::Asset::AssetRegistry::ScanOperation::InspectMetadata)
                {
                    std::error_code error;
                    removedSource = std::filesystem::remove(scenePath, error);
                    REQUIRE_FALSE(error);
                    REQUIRE(removedSource);
                }
                return std::error_code{};
            });
        auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
            Ant::Asset::AssetType::Scene);
        REQUIRE(
            registry.RegisterDependencyExtractor(
                        Ant::Asset::AssetType::Scene,
                        Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(
                            extractor))
                .IsRegistered());

        auto preparation = registry.PrepareContentRoots(
            "DependencyOpen",
            std::vector<Ant::Asset::AssetContentRoot>{
                { .m_Name = "Game", .m_Path = root.GetPath() },
            });
        REQUIRE(removedSource);
        REQUIRE_FALSE(preparation.HasValue());
        CHECK(
            preparation.GetError().m_Code ==
            Ant::Asset::AssetRegistryPrepareErrorCode::DependencyOpenFailure);
    }

    SECTION("extractor AllocationFailed is preserved")
    {
        ScopedAssetPublicationRoot root("AntAssetPublication-ExtractorAllocation");
        root.Write("Scene.antscene", "scene");
        root.Write(
            "Scene.antmeta",
            R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Scene"})");
        Ant::Asset::AssetRegistry registry;
        auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
            Ant::Asset::AssetType::Scene);
        extractor->m_bReturnFailure = true;
        extractor->m_FailureCode =
            Ant::Asset::AssetDependencyExtractionErrorCode::AllocationFailed;
        REQUIRE(
            registry.RegisterDependencyExtractor(
                        Ant::Asset::AssetType::Scene,
                        Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(
                            extractor))
                .IsRegistered());

        auto preparation = registry.PrepareContentRoots(
            "ExtractorAllocation",
            std::vector<Ant::Asset::AssetContentRoot>{
                { .m_Name = "Game", .m_Path = root.GetPath() },
            });
        REQUIRE_FALSE(preparation.HasValue());
        CHECK(
            preparation.GetError().m_Code ==
            Ant::Asset::AssetRegistryPrepareErrorCode::AllocationFailed);
    }
}

TEST_CASE(
    "Prepared acquisition rejects persistent references whose ID and path name different assets",
    "[Asset][Publication][Acquisition][AliasConflict]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-AliasConflict");
    root.Write("MeshA.antmesh", "mesh-a");
    root.Write(
        "MeshA.antmeta",
        R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"StaticMesh"})");
    root.Write("MeshB.antmesh", "mesh-b");
    root.Write(
        "MeshB.antmeta",
        R"({"FileVersion":1,"Id":"22222222-3333-4444-5555-666666666666","Type":"StaticMesh"})");
    root.Write("SceneA.antscene", "scene-a");
    root.Write(
        "SceneA.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Scene"})");
    root.Write("SceneB.antscene", "scene-b");
    root.Write(
        "SceneB.antmeta",
        R"({"FileVersion":1,"Id":"bbbbbbbb-cccc-dddd-eeee-ffffffffffff","Type":"Scene"})");

    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    Ant::Asset::AssetRegistry registry;
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());
    REQUIRE(
        registry.ScanContentRoots(
                    "AliasConflict",
                    std::vector<Ant::Asset::AssetContentRoot>{
                        { .m_Name = "Game", .m_Path = root.GetPath() },
                    })
            .m_bPublished);

    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Asset::AssetAcquisitionLedger ledger;
    const std::uint64_t managerRevision = manager.GetMutationRevision();
    const std::size_t loadedCount = manager.GetLoadedCount();

    extractor->m_Dependencies = { Ant::Asset::AssetReference::FromIdAndPath(
        ParseAssetId("11111111-2222-3333-4444-555555555555"),
        ParseAssetPath("asset://Game/MeshB.antmesh"),
        Ant::Asset::AssetType::StaticMesh) };
    auto dependencyAlias =
        manager.PreparePathlessSceneDependencyAcquisitionReplacement({
            .m_AuthoritativeSceneContent = BytesOf("pathless-alias-content"),
            .m_CurrentLedger = &ledger,
        });
    REQUIRE_FALSE(dependencyAlias.HasValue());
    CHECK(
        dependencyAlias.GetError().m_Code ==
        Ant::Asset::AssetAcquisitionPrepareErrorCode::InvalidDependencyReference);
    CHECK(manager.GetMutationRevision() == managerRevision);
    CHECK(manager.GetLoadedCount() == loadedCount);
    CHECK_FALSE(registry.IsMutationActive());

    extractor->m_Dependencies.clear();
    const Ant::Asset::AssetReference sceneAlias =
        Ant::Asset::AssetReference::FromIdAndPath(
            ParseAssetId("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"),
            ParseAssetPath("asset://Game/SceneB.antscene"),
            Ant::Asset::AssetType::Scene);
    auto sceneAliasPreparation = manager.PrepareAcquisitionReplacement({
        .m_Scene = sceneAlias,
        .m_AuthoritativeSceneContent = BytesOf("scene-alias-content"),
        .m_CurrentLedger = &ledger,
    });
    REQUIRE_FALSE(sceneAliasPreparation.HasValue());
    CHECK(
        sceneAliasPreparation.GetError().m_Code ==
        Ant::Asset::AssetAcquisitionPrepareErrorCode::DependencyExtractionFailed);
    CHECK(manager.GetMutationRevision() == managerRevision);
    CHECK(manager.GetLoadedCount() == loadedCount);
    CHECK_FALSE(registry.IsMutationActive());
}

TEST_CASE(
    "Prepared Registry publication rejects wrong stale and configuration-drift destinations",
    "[Asset][Publication][Registry][Stale]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-Stale");
    root.Write("Mesh.antmesh", "ANTMESH 1\npositions 0\nindices 0\nend\n");

    Ant::Asset::AssetRegistry registry;
    Ant::Asset::AssetRegistry wrongRegistry;
    auto wrongDestination = registry.PrepareContentRoots(
        "WrongDestination",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(wrongDestination.HasValue());
    CHECK(
        wrongRegistry.PublishPreparedPublication(
            std::move(wrongDestination.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::WrongRegistry);
    CHECK(wrongDestination.GetValue().IsPrepared());
    CHECK(
        registry.PublishPreparedPublication(
            std::move(wrongDestination.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::Published);

    auto staleSnapshot = registry.PrepareContentRoots(
        "StaleSnapshot",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(staleSnapshot.HasValue());
    registry.Clear();
    CHECK(
        registry.PublishPreparedPublication(std::move(staleSnapshot.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::StaleSnapshot);
    CHECK(registry.EnumerateAssets().empty());

    auto configurationDrift = registry.PrepareContentRoots(
        "ConfigurationDrift",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(configurationDrift.HasValue());
    auto textureExtractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Texture);
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Texture,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(
                        textureExtractor))
            .IsRegistered());
    CHECK(
        registry.PublishPreparedPublication(std::move(configurationDrift.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::ExtractorConfigurationChanged);
    CHECK(registry.EnumerateAssets().empty());
}

TEST_CASE(
    "Prepared Registry tokens and configured Registries retain explicit move ownership",
    "[Asset][Publication][Registry][Move]")
{
    ScopedAssetPublicationRoot root("AntAssetPublication-Move");
    root.Write("Scene.antscene", "scene-generation");
    root.Write(
        "Scene.antmeta",
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Scene"})");

    Ant::Asset::AssetRegistry registry;
    auto extractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    REQUIRE(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(extractor))
            .IsRegistered());

    auto firstPreparation = registry.PrepareContentRoots(
        "First",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    auto secondPreparation = registry.PrepareContentRoots(
        "Second",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(firstPreparation.HasValue());
    REQUIRE(secondPreparation.HasValue());

    Ant::Asset::PreparedAssetRegistryPublication moved(
        std::move(firstPreparation.GetValue()));
    CHECK_FALSE(firstPreparation.GetValue().IsPrepared());
    CHECK(moved.IsPrepared());
    moved = std::move(secondPreparation.GetValue());
    CHECK_FALSE(secondPreparation.GetValue().IsPrepared());
    CHECK(moved.IsPrepared());

    auto staleByRegistryMove = registry.PrepareContentRoots(
        "RegistryMove",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(staleByRegistryMove.HasValue());
    const std::uint64_t configuredRevision =
        registry.GetExtractorConfigurationRevision();
    Ant::Asset::AssetRegistry movedRegistry(std::move(registry));
    CHECK(movedRegistry.GetExtractorConfigurationRevision() == configuredRevision);
    CHECK(
        registry.PublishPreparedPublication(std::move(staleByRegistryMove.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::StaleSnapshot);
    CHECK(
        movedRegistry.PublishPreparedPublication(
            std::move(staleByRegistryMove.GetValue())) ==
        Ant::Asset::AssetRegistryPublishStatus::WrongRegistry);

    auto replacementExtractor = Ant::MakeShared<RecordingDependencyExtractor>(
        Ant::Asset::AssetType::Scene);
    CHECK(
        registry.RegisterDependencyExtractor(
                    Ant::Asset::AssetType::Scene,
                    Ant::SharedPtr<const Ant::Asset::IAssetDependencyExtractor>(
                        replacementExtractor))
            .IsRegistered());

    const auto legacyScan = movedRegistry.ScanContentRoots(
        "ConfiguredLegacyScan",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root.GetPath() },
        });
    REQUIRE(legacyScan.m_bPublished);
    CHECK(extractor->m_CallCount >= 4);
    REQUIRE(movedRegistry.EnumerateAssets().size() == 1);
    CHECK(movedRegistry.EnumerateAssets()[0].m_Type == Ant::Asset::AssetType::Scene);
}
