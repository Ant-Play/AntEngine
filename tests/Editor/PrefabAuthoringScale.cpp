#include "Actor.h"
#include "EditorContext.h"
#include "Logging/Log.h"
#include "PrefabDocument.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"

#include <array>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <Windows.h>
#include <Psapi.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace
{
    using Json = Ant::Json::Value;
    using Clock = std::chrono::steady_clock;
    using Ant::Scene::SceneObjectId;
    using namespace Ant::Serialization;
    namespace fs = std::filesystem;

    struct Fixture final
    {
        Ant::Asset::AssetReference m_Asset;
        Ant::Guid m_SceneId;
        SceneObjectId m_TemplateActor;
        SceneObjectId m_TemplateRoot;
        SceneObjectId m_TemplateChild;
        std::vector<PrefabInstance> m_Instances;
        std::uint64_t m_InitialSceneBytes = 0;
        std::string m_Blueprint;
        bool m_Production = false;
    };

    void Check(bool condition, std::string_view message)
    {
        if (!condition)
            throw std::runtime_error(std::string(message));
    }

    void Check(const Ant::Status& status, std::string_view operation)
    {
        if (!status)
            throw std::runtime_error(std::string(operation) + ": " + status.GetError());
    }

    template <typename T>
    T Require(Ant::Result<T, std::string> result)
    {
        if (!result)
            throw std::runtime_error(result.GetError());
        return std::move(result.GetValue());
    }

    template <typename T>
    T Require(Ant::Result<T, SceneOperationFailure> result)
    {
        if (!result)
        {
            for (const auto& diagnostic : result.GetError().m_Diagnostics.GetRecords())
                if (diagnostic.m_Severity == SerializationDiagnosticSeverity::Error)
                    throw std::runtime_error(diagnostic.m_Message);
            throw std::runtime_error("scene serialization failed without an error diagnostic");
        }
        return std::move(result.GetValue());
    }

    void WriteFile(const fs::path& path, std::string_view bytes)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        Check(static_cast<bool>(file), "could not write benchmark fixture");
    }

    std::string InstanceLabel(std::size_t index)
    {
        return "Placement " + std::to_string(index);
    }

    bool HasOverride(std::size_t index)
    {
        return index % 10 == 0;
    }

    Fixture CreateFixture(const fs::path& project, const fs::path& sceneFile,
                          const fs::path& prefabFile, std::size_t count, bool production)
    {
        WriteFile(project,
            R"({"FileVersion":1,"Name":"PrefabAuthoringScale","ContentRoots":[{"Name":"Game","Path":"Content"}]})");
        Ant::Editor::EditorContext context;
        if (production)
            for (const auto* directory : {"Meshes", "Materials", "Textures"})
                fs::copy(fs::path(ANT_PREFAB_SCALE_ASSETS) / directory, sceneFile.parent_path() / directory,
                    fs::copy_options::recursive);
        const auto opened = context.OpenProject(project);
        Check(opened.IsValid(), opened.GetErrorMessage());
        auto& doc = context.GetDocument();
        Check(doc.New(), "new fixture document");
        if (production)
            Check(doc.CreateMeshActor(Ant::Asset::AssetReference("asset://Game/Meshes/Triangle.antmesh")), "create production fixture actor");
        else
            Check(doc.CreateActor("Module"), "create fixture actor");
        const auto sourceActor = doc.GetSelectedActorId();
        if (production)
        {
            Check(doc.RenameActor(sourceActor, "Module"), "name production fixture actor");
            const auto* actor = context.GetWorld().GetSceneObjectRegistry().ResolveActor(sourceActor).m_Actor;
            Check(actor && actor->GetRootComponent(), "production fixture is missing a mesh root");
            Check(doc.SetProperty(actor->GetRootComponent()->GetSceneObjectId(), "Material",
                Ant::Reflection::PropertyValue::FromAssetReference("asset://Game/Materials/Checker.antmat")), "bind material to production prefab");
        }
        Check(doc.AddComponent(sourceActor, "SceneComponent"), "add fixture child component");
        const SceneValidationServices services{&context.GetTypeRegistry(), &context.GetActorTypeCatalog()};
        const auto authored = Require(CaptureSceneDocument(context.GetWorld(), doc.GetSceneId(), services));
        const auto prefab = Require(MakePrefabDocument(authored.GetDocument(), sourceActor));
        const auto& base = prefab.m_Template.m_Actors.front();
        Check(base.m_Components.size() == 2, "fixture prefab must contain root and child components");
        Fixture fixture;
        fixture.m_Production = production;
        fixture.m_Asset = Ant::Asset::AssetReference::FromIdAndPath(
            Require(Ant::Asset::AssetId::Persistent(prefab.m_Template.m_SceneId)),
            Require(Ant::Asset::AssetPath::Parse("asset://Game/Module.antprefab")),
            Ant::Asset::AssetType::Prefab);
        fixture.m_TemplateActor = base.m_Id;
        fixture.m_TemplateRoot = base.m_RootComponentId;
        fixture.m_TemplateChild = base.m_Components[1].m_Id;
        WriteFile(prefabFile, Require(WritePrefabDocument(prefab, services)));

        SceneDocument scene;
        scene.m_SceneId = Ant::Guid::NewGuid();
        Check(count <= scene.m_ComponentOrder.max_size() / 2,
              "instance count cannot fit the scene's component order");
        scene.m_Actors.reserve(count);
        scene.m_ComponentOrder.reserve(count * 2);
        scene.m_PrefabInstances.reserve(count);
        for (std::size_t index = 0; index < count; ++index)
        {
            (void)Require(PlacePrefab(scene, prefab, fixture.m_Asset));
            if (!HasOverride(index))
                continue;
            for (auto& property : scene.m_Actors.back().m_Properties)
                if (property.m_Name == "DebugLabel")
                    property.m_Value = Ant::Reflection::PropertyValue::FromString(InstanceLabel(index));
            scene.m_PrefabInstances.back().m_Overrides.insert({base.m_Id, "DebugLabel"});
        }
        fixture.m_SceneId = scene.m_SceneId;
        fixture.m_Instances = scene.m_PrefabInstances;
        const auto validated = Require(ValidateSceneDocument(std::move(scene), services));
        const auto bytes = Require(WriteSceneDocument(validated));
        WriteFile(sceneFile, bytes);
        fixture.m_InitialSceneBytes = bytes.size();
        fixture.m_Blueprint = bytes;
        return fixture;
    }

    std::optional<std::uint64_t> ProcessPeakResidentBytes()
    {
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS counters{};
        counters.cb = static_cast<DWORD>(sizeof(counters));
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, counters.cb))
            return counters.PeakWorkingSetSize;
#elif defined(__linux__) || defined(__APPLE__)
        rusage counters{};
        if (getrusage(RUSAGE_SELF, &counters) == 0)
        {
#if defined(__APPLE__)
            return static_cast<std::uint64_t>(counters.ru_maxrss);
#else
            return static_cast<std::uint64_t>(counters.ru_maxrss) * 1024;
#endif
        }
#endif
        return std::nullopt;
    }

    Json PeakValue(std::optional<std::uint64_t> sample)
    {
        return sample ? Json::FromUInt64(*sample) : Json::Null();
    }

    template <typename Operation>
    double TimeOperation(std::string_view name, Operation&& operation)
    {
        const auto begin = Clock::now();
        const auto result = operation();
        const auto end = Clock::now();
        Check(result, name);
        return std::chrono::duration<double, std::milli>(end - begin).count();
    }

    void VerifyReopened(const Ant::Editor::EditorContext& context, const Fixture& fixture,
                        std::string_view bytes, SceneObjectId added)
    {
        const auto& doc = context.GetDocument();
        Check(doc.GetSceneId() == fixture.m_SceneId && !doc.IsDirty() && !doc.CanUndo(),
              "reopen changed authored scene identity or retained the previous editing session");
        Check(context.GetWorld().GetActorCount() == fixture.m_Instances.size() + 1,
              "reopened World is missing an instance");
        const SceneValidationServices services{&context.GetTypeRegistry(), &context.GetActorTypeCatalog()};
        const auto validated = Require(ParseMigrateValidateSceneDocument(
            std::as_bytes(std::span(bytes)), services));
        const auto& saved = validated.GetDocument();
        Check(saved.m_PrefabInstances.size() == fixture.m_Instances.size() + 1,
              "saved scene lost prefab metadata");
        const auto& objects = context.GetWorld().GetSceneObjectRegistry();
        for (std::size_t index = 0; index < fixture.m_Instances.size(); ++index)
        {
            const auto& expected = fixture.m_Instances[index];
            const auto& actual = saved.m_PrefabInstances[index];
            Check(actual.m_Actor == expected.m_Actor && actual.m_Asset == fixture.m_Asset &&
                  actual.m_Revision == expected.m_Revision && actual.m_Mapping == expected.m_Mapping &&
                  actual.m_Overrides == expected.m_Overrides,
                  "saved prefab mapping, version or explicit override changed");
            const auto* actor = objects.ResolveActor(expected.m_Actor).m_Actor;
            Check(actor && actor->GetDebugLabel() == (HasOverride(index) ? InstanceLabel(index) : "Module"),
                  "reopened World lost an actor identity or its override value");
            const auto* root = actor->GetRootComponent();
            const auto childId = expected.m_Mapping.at(fixture.m_TemplateChild);
            const auto* child = dynamic_cast<const Ant::Scene::SceneComponent*>(
                objects.ResolveComponent(childId).m_Component);
            Check(root && root->GetSceneObjectId() == expected.m_Mapping.at(fixture.m_TemplateRoot) &&
                  child && child->GetAttachParent() == root, "reopened instance lost its component identities or attachment");
            if (fixture.m_Production)
            {
                const auto* mesh = dynamic_cast<const Ant::Scene::StaticMeshComponent*>(root);
                Check(mesh && context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle()) &&
                    context.GetAssetManager().ResolveMaterial(mesh->GetLoadedMaterialHandle()),
                    "production instance lost loaded mesh or material handles");
            }
        }
        const auto placed = doc.GetPrefabInstance(added);
        Check(placed && placed->m_Asset == fixture.m_Asset &&
              placed->m_Mapping.at(fixture.m_TemplateActor) == added && placed->m_Overrides.empty(),
              "reopened Editor document lost the newly placed instance metadata");
        const auto first = doc.GetPrefabInstance(fixture.m_Instances.front().m_Actor);
        Check(first && first->m_Mapping == fixture.m_Instances.front().m_Mapping &&
              first->m_Overrides == fixture.m_Instances.front().m_Overrides,
              "reopened Editor document lost the restored instance mapping or override");
    }

    Json TimingBreakdown(const Ant::Editor::EditorSceneDocument& doc, double elapsed)
    {
        const auto timing = doc.GetLastEditTiming();
        return Json::FromObject({
            {"totalMs", Json::FromDouble(elapsed)}, {"documentCopyMs", Json::FromDouble(timing.m_DocumentCopyMs)},
            {"validationMs", Json::FromDouble(timing.m_ValidationMs)}, {"templateReadMs", Json::FromDouble(timing.m_TemplateReadMs)},
            {"indexMs", Json::FromDouble(timing.m_IndexMs)},
            {"worldPublicationMs", Json::FromDouble(timing.m_WorldPublicationMs)}, {"saveMs", Json::FromDouble(timing.m_SaveMs)},
            {"affectedObjects", Json::FromUInt64(timing.m_AffectedObjects)}, {"historyBytes", Json::FromUInt64(doc.GetHistoryBytes())},
        });
    }

    Json Run(const fs::path& scratch, std::size_t count, std::size_t repetitions, std::uint64_t seed,
             bool production, bool& withinBudgets)
    {
        const auto run = fs::absolute(scratch) / ("PrefabAuthoringScale-" + Ant::Guid::NewGuid().ToString());
        const auto content = run / "Content";
        const auto project = run / "Scale.antproject";
        const auto scene = content / "Scale.antscene";
        const auto prefab = content / "Module.antprefab";
        fs::create_directories(content);
        try
        {
            const auto fixture = CreateFixture(project, scene, prefab, count, production);
            Json::Object timings;
            Json::Object percentiles;
            Json::Array samples;
            constexpr std::array<const char*, 5> operations{"place", "delete", "undo", "save", "reopen"};
            std::array<std::vector<double>, operations.size()> measurements;
            std::mt19937_64 random(seed);
            constexpr std::size_t Warmup = 3;
            std::optional<std::uint64_t> peakBefore;
            std::optional<std::uint64_t> peakAfter;
            std::uint64_t savedBytes = 0;
            {
                Ant::Editor::EditorContext context;
                const auto opened = context.OpenProject(project);
                Check(opened.IsValid(), opened.GetErrorMessage());
                auto& doc = context.GetDocument();
                peakBefore = ProcessPeakResidentBytes();

                timings.emplace("open", Json::FromDouble(TimeOperation("open scene", [&] { return doc.Open(scene); })));
                Check(context.GetWorld().GetActorCount() == count, "open loaded the wrong instance count");
                SceneObjectId added;
                for (std::size_t iteration = 0; iteration < repetitions + Warmup; ++iteration)
                {
                    const auto target = static_cast<std::size_t>(random() % count);
                    const auto removed = fixture.m_Instances[target].m_Actor;
                    const auto unaffected = fixture.m_Instances[(target + 1) % count].m_Actor;
                    const auto* before = context.GetWorld().GetSceneObjectRegistry().ResolveActor(unaffected).m_Actor;
                    Json::Object sample{{"deleteInstanceIndex", Json::FromUInt64(target)}};
                    const auto timed = [&](std::size_t index, auto&& action) {
                        const auto elapsed = TimeOperation(operations[index], action);
                        if (iteration >= Warmup)
                        {
                            measurements[index].push_back(elapsed);
                            sample.emplace(operations[index], TimingBreakdown(doc, elapsed));
                        }
                    };
                    timed(0, [&] { return doc.PlacePrefab(fixture.m_Asset); });
                    added = doc.GetSelectedActorId();
                    Check(added.IsValid() && context.GetWorld().GetActorCount() == count + 1, "place did not publish a new instance");
                    timed(1, [&] { return doc.DeleteActor(removed); });
                    Check(context.GetWorld().GetActorCount() == count && !doc.GetPrefabInstance(removed),
                          "delete left world objects or prefab metadata");
                    timed(2, [&] { return doc.Undo(); });
                    Check(context.GetWorld().GetActorCount() == count + 1, "undo did not restore the deleted instance");
                    if (count > 1)
                        Check(context.GetWorld().GetSceneObjectRegistry().ResolveActor(unaffected).m_Actor == before,
                            "an unrelated live actor was replaced during the edit");
                    if (production)
                        for (auto id : {added, removed})
                        {
                            const auto* actor = context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor;
                            const auto* mesh = actor ? dynamic_cast<const Ant::Scene::StaticMeshComponent*>(actor->GetRootComponent()) : nullptr;
                            Check(mesh && context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle()) &&
                                context.GetAssetManager().ResolveMaterial(mesh->GetLoadedMaterialHandle()),
                                "place or undo did not publish the mesh and material bindings");
                        }
                    timed(3, [&] { return doc.Save(); });
                    timed(4, [&] { return doc.Reopen(); });
                    Check(context.GetWorld().GetActorCount() == count + 1, "reopen did not restore the saved instances");
                    if (iteration >= Warmup)
                        samples.push_back(Json::FromObject(std::move(sample)));
                    if (iteration + 1 != repetitions + Warmup)
                    {
                        WriteFile(scene, fixture.m_Blueprint);
                        Check(doc.Reopen(), "restore the benchmark's starting scene");
                    }
                }
                peakAfter = ProcessPeakResidentBytes();
                const auto bytes = Require(Ant::Asset::ReadAssetSourceFile(scene));
                savedBytes = bytes.size();
                VerifyReopened(context, fixture, bytes, added);
            }
            for (std::size_t i = 0; i < operations.size(); ++i)
            {
                auto& ms = measurements[i];
                std::ranges::sort(ms);
                const auto p50 = ms[(ms.size() + 1) / 2 - 1];
                const auto p95 = ms[(ms.size() * 95 + 99) / 100 - 1];
                timings.emplace(operations[i], Json::FromDouble(p50));
                percentiles.emplace(operations[i], Json::FromObject({{"p50", Json::FromDouble(p50)},
                    {"p95", Json::FromDouble(p95)}, {"max", Json::FromDouble(ms.back())}}));
                const double limit = i < 3 ? 50.0 : 1000.0;
                if (count == 1000) withinBudgets &= p95 <= limit;
            }
            // The fixture owns these named files and directories under the unique run directory.
            std::error_code ignored;
            fs::remove(scene, ignored);
            fs::remove(prefab, ignored);
            fs::remove(project, ignored);
            if (production)
            {
                for (const auto* name : {"Meshes/Triangle.antmesh", "Meshes/Triangle.antmeta", "Materials/Checker.antmat",
                                         "Materials/Checker.antmeta", "Textures/Checker.anttex", "Textures/Checker.antmeta",
                                         "Meshes", "Materials", "Textures"})
                    fs::remove(content / name, ignored);
            }
            fs::remove(content, ignored);
            fs::remove(run, ignored);
            return Json::FromObject({
                {"initialInstances", Json::FromUInt64(count)},
                {"fixture", Json::FromString(production ? "mesh-material-texture-prefab" : "scene-component-prefab")},
                {"savedInstances", Json::FromUInt64(count + 1)},
                {"componentsPerInstance", Json::FromUInt64(2)},
                {"verifiedOverrides", Json::FromUInt64((count - 1) / 10 + 1)},
                {"initialSceneBytes", Json::FromUInt64(fixture.m_InitialSceneBytes)},
                {"savedSceneBytes", Json::FromUInt64(savedBytes)},
                {"operationMs", Json::FromObject(std::move(timings))},
                {"percentilesMs", Json::FromObject(std::move(percentiles))},
                {"samples", Json::FromArray(std::move(samples))},
                {"processPeakResidentBytesBeforeOpen", PeakValue(peakBefore)},
                {"processPeakResidentBytesAfterReopen", PeakValue(peakAfter)},
                {"verified", Json::FromBool(true)},
            });
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(std::string(error.what()) + " (fixture: " + run.string() + ")");
        }
    }
}

int main(int argc, char** argv)
{
    try
    {
        Ant::Core::Logger::Get().ClearSinks();
        constexpr std::array<std::size_t, 3> scales{10, 100, 1000};
        std::optional<std::size_t> selected;
        std::size_t samples = 30;
        std::uint64_t seed = 57721;
        bool enforce = false;
        bool production = false;
        bool withinBudgets = true;
        fs::path output;
        fs::path scratch(ANT_PREFAB_SCALE_SCRATCH);
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view arg(argv[index]);
            if (arg == "--instances" && index + 1 < argc)
            {
                const std::string_view text(argv[++index]);
                std::size_t count = 0;
                const auto result = std::from_chars(text.data(), text.data() + text.size(), count);
                Check(result.ec == std::errc{} && result.ptr == text.data() + text.size() && count > 0,
                      "--instances requires a positive integer");
                selected = count;
            }
            else if (arg == "--scratch" && index + 1 < argc)
                scratch = fs::path(argv[++index]);
            else if (arg == "--output" && index + 1 < argc)
                output = fs::path(argv[++index]);
            else if (arg == "--enforce-budgets")
                enforce = true;
            else if (arg == "--production")
                production = true;
            else if ((arg == "--samples" || arg == "--seed") && index + 1 < argc)
            {
                const std::string_view input(argv[++index]);
                std::uint64_t number = 0;
                const auto result = std::from_chars(input.data(), input.data() + input.size(), number);
                Check(result.ec == std::errc{} && result.ptr == input.data() + input.size(), "expected an unsigned integer");
                if (arg == "--seed") seed = number;
                else
                {
                    Check(number >= 30 && number <= 1000, "--samples requires 30 to 1000 measured repetitions");
                    samples = static_cast<std::size_t>(number);
                }
            }
            else
                throw std::runtime_error("usage: AntPrefabAuthoringScale [--instances N] [--samples N] [--seed N] [--scratch DIRECTORY] [--output FILE] [--production] [--enforce-budgets]");
        }
        Json::Array cases;
        if (selected)
            cases.push_back(Run(scratch, *selected, samples, seed, production, withinBudgets));
        else
            for (const auto count : scales)
                cases.push_back(Run(scratch, count, samples, seed, production, withinBudgets));

        auto report = Ant::Json::TryWrite(Json::FromObject({
            {"version", Json::FromInt64(2)},
            {"benchmark", Json::FromString("PrefabAuthoringScale")},
            {"configuration", Json::FromString(ANT_PREFAB_SCALE_CONFIGURATION)},
            {"revision", Json::FromString(ANT_PREFAB_SCALE_REVISION)},
            {"seed", Json::FromUInt64(seed)},
            {"sampleCount", Json::FromUInt64(samples)},
            {"withinBudgets", Json::FromBool(withinBudgets)},
            {"timingScope", Json::FromString("Wall-clock per operation, after three warmups. Fixture restoration between repetitions excluded.")},
            {"memoryScope", Json::FromString("Process lifetime high-water resident memory (Windows peak working set), including fixture creation and any earlier cases in the same process")},
            {"results", Json::FromArray(std::move(cases))},
        }), false);
        Check(report.HasValue(), "could not encode benchmark results");
        if (!output.empty()) WriteFile(output, report.GetValue());
        std::cout << report.GetValue() << '\n';
        return enforce && !withinBudgets ? 2 : 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
