#include "GameInstance.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "Logging/Log.h"
#include "ManagedScriptBackend.h"
#include "PointLightComponent.h"
#include "ScriptComponent.h"
#include "Serialization/Json.h"
#include "SkyLightComponent.h"
#include "StaticMeshComponent.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Ant::Game
{
    using namespace Ant::Asset;
    using namespace Ant::Serialization;

    namespace
    {
        ANT_DEFINE_LOG_CATEGORY_STATIC(LogRegionPublication, Log, VeryVerbose);

        double Coordinate(const Json::Value& value)
        {
            double number;
            switch (value.GetType())
            {
            case Json::ValueType::Number: number = value.GetNumber(); break;
            case Json::ValueType::Integer: number = static_cast<double>(value.GetInteger()); break;
            case Json::ValueType::UnsignedInteger: number = static_cast<double>(value.GetUnsignedInteger()); break;
            default: throw std::runtime_error("region coordinates and radii must be numeric");
            }
            if (!std::isfinite(number) || std::abs(number) > 1e9)
                throw std::runtime_error("region coordinate or radius is outside world limits");
            return number;
        }

        Math::Vector3 RegionPoint(const Json::Value& value, std::string_view field)
        {
            if (value.GetType() != Json::ValueType::Array || value.GetArray().size() != 3)
                throw std::runtime_error("region " + std::string(field) + " requires three coordinates");
            const auto& coordinates = value.GetArray();
            return {Coordinate(coordinates[0]), Coordinate(coordinates[1]), Coordinate(coordinates[2])};
        }
    }

    void GameInstance::LoadRegionLayout(std::string_view bytes)
    {
        auto parsed = Json::Parse(bytes, "Game/regions.json");
        if (!parsed) throw std::runtime_error("invalid region layout: " + parsed.GetError().m_Message);
        if (parsed.GetValue().GetType() != Json::ValueType::Object) throw std::runtime_error("expected region layout object");
        const auto& fields = parsed.GetValue().GetObject();
        const auto version = fields.at("Version").ReadInt();
        if (!version || version.GetValue() != 1 || fields.size() != 2)
            throw std::runtime_error("unsupported region layout");
        if (fields.at("Regions").GetType() != Json::ValueType::Array) throw std::runtime_error("expected Regions array");
        const auto& records = fields.at("Regions").GetArray();
        if (records.size() > 1024) throw std::runtime_error("region layout exceeds 1024 records");
        for (const auto& record : records)
        {
            if (record.GetType() != Json::ValueType::Object) throw std::runtime_error("expected region record object");
            const auto& fields = record.GetObject();
            const auto center = fields.find("StreamingCenter");
            if (fields.size() != (center == fields.end() ? 4u : 5u))
                throw std::runtime_error("invalid region layout record");
            if (fields.at("Scene").GetType() != Json::ValueType::String) throw std::runtime_error("expected region Scene reference");
            const auto text = fields.at("Scene").GetString();
            const auto ref = AssetReference::Parse(text);
            if (!ref || !ref.GetValue().IsValid()) throw std::runtime_error("invalid additive scene reference " + text);
            const auto id = ResolveAssetReference(m_Registry, ref.GetValue(), AssetType::Scene).m_Id;
            if (m_Scenes.erase(id) != 1)
                throw std::runtime_error("additive scene must be listed once among DeferredScenes: " + text);
            const auto origin = RegionPoint(fields.at("Origin"), "Origin");
            Region region{
                .m_Origin = origin,
                .m_StreamingCenter = center == fields.end() ? origin : RegionPoint(center->second, "StreamingCenter"),
                .m_LoadRadius = Coordinate(fields.at("LoadRadius")),
                .m_UnloadRadius = Coordinate(fields.at("UnloadRadius")),
            };
            if (region.m_LoadRadius <= 0 || region.m_UnloadRadius < region.m_LoadRadius)
                throw std::runtime_error("region radii must satisfy 0 < LoadRadius <= UnloadRadius: " + text);
            m_Regions.emplace(id, std::move(region));
        }
    }

    Ant::Scene::ActorHandle GameInstance::FindCamera() const
    {
        Ant::Scene::ActorHandle camera;
        m_World.ForEachActor([&](const Scene::Actor& actor) {
            const auto* component = actor.GetComponent<Scene::CameraComponent>();
            if (!camera.IsValid() && component && component->IsActive() && !GetActorRegion(actor.GetHandle()))
                camera = actor.GetHandle();
        });
        return camera;
    }

    void GameInstance::SetRegionCamera(const Math::Vector3& position, const std::optional<Math::Quaternion>& rotation,
                                       std::optional<double> fieldOfView)
    {
        auto* actor = m_World.ResolveActor(FindCamera());
        if (!actor) throw std::runtime_error("region route requires a persistent camera actor");
        auto* camera = actor->GetComponent<Scene::CameraComponent>();
        if (m_RegionLensOwner != actor->GetSceneObjectId())
        {
            m_RegionLensOwner = actor->GetSceneObjectId();
            m_RegionDefaultFov.reset();
        }
        if (fieldOfView || m_RegionDefaultFov)
        {
            if (!m_RegionDefaultFov) m_RegionDefaultFov = camera->GetFieldOfViewYDegrees();
            const double fov = fieldOfView.value_or(*m_RegionDefaultFov);
            if (fov != camera->GetFieldOfViewYDegrees())
                camera->SetPerspective(fov, camera->GetAspectRatio(), camera->GetNearClipPlane(), camera->GetFarClipPlane());
            if (!fieldOfView) m_RegionDefaultFov.reset();
        }
        auto transform = camera->GetWorldTransform();
        transform.SetPosition(position);
        if (rotation) transform.SetRotation(*rotation);
        if (const auto* parent = camera->GetAttachParent())
            transform.SetToRelativeTransform(parent->GetWorldTransform());
        camera->SetRelativeTransform(transform);
    }

    std::vector<AssetId> GameInstance::GetActiveRegions() const
    {
        std::vector<AssetId> active;
        for (const auto& [id, region] : m_Regions)
            if (region.m_bActive) active.push_back(id);
        return active;
    }

    std::size_t GameInstance::GetPendingRegionCount() const noexcept
    {
        return static_cast<std::size_t>(std::ranges::count_if(m_Regions, [](const auto& entry) {
            return entry.second.m_Ticket && !entry.second.m_bActive;
        }));
    }

    AssetId GameInstance::ResolveRegionReference(std::string_view reference) const
    {
        AssetId id;
        if (const auto parsed = AssetId::Parse(reference); parsed) id = parsed.GetValue();
        else if (const auto asset = AssetReference::Parse(reference); asset && asset.GetValue().IsValid())
            id = ResolveAssetReference(m_Registry, asset.GetValue(), AssetType::Scene).m_Id;
        if (!m_Regions.contains(id))
            throw std::runtime_error("unknown walk route additive region " + std::string(reference));
        return id;
    }

    std::string_view GameInstance::GetRegionError(AssetId id) const noexcept
    {
        const auto found = m_Regions.find(id);
        return found == m_Regions.end() ? std::string_view{} : std::string_view(found->second.m_Failure);
    }

    std::optional<AssetId> GameInstance::GetActorRegion(Scene::ActorHandle actor) const
    {
        for (const auto& [id, region] : m_Regions)
            if (std::ranges::find(region.m_Actors, actor) != region.m_Actors.end()) return id;
        return {};
    }

    void GameInstance::PrepareRegion(AssetId id, Region& region, bool collectPipelineInputs)
    {
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        for (const auto asset : m_Stream.Assets(region.m_Ticket))
        {
            const auto& entry = *m_Registry.FindById(asset);
            auto& handle = region.m_Handles.try_emplace(asset).first->second;
            const auto loaded = m_Assets.Load(AssetReference::FromIdAndPath(asset, entry.m_Path, entry.m_Type));
            if (!loaded.IsValid()) throw std::runtime_error(loaded.GetErrorMessage());
            handle = loaded.m_Handle;
        }
        const auto document = m_Assets.ResolveSceneDocument(region.m_Handles.at(id));
        if (!document) throw std::runtime_error("missing decoded region scene");
        const auto acquired = Clock::now();
        const auto services = m_Services.Get();
        auto validated = ValidateSceneDocument(SceneDocument(*document), services);
        if (!validated) throw std::runtime_error("region scene validation failed");
        auto staging = InstantiateSceneDocument(std::move(validated.GetValue()), services);
        if (!staging) throw std::runtime_error("region scene instantiation failed");
        auto checked = ValidateResolvedStagingScene(staging.GetValue(), services);
        if (!checked) throw std::runtime_error("region scene reference validation failed");
        if (collectPipelineInputs)
        {
            auto& inputs = region.m_PipelineInputs;
            staging.GetValue().VisitStagedActors([&](const Scene::Actor& actor) {
                actor.ForEachComponent([&](const Scene::ActorComponent& component) {
                    if (!component.IsActive()) return;
                    if (const auto* mesh = dynamic_cast<const Scene::StaticMeshComponent*>(&component))
                    {
                        const auto handle = FindAsset(mesh->GetStaticMeshReference(), AssetType::StaticMesh, region.m_Handles);
                        if (handle.IsValid())
                            inputs.m_Meshes.push_back({handle,
                                FindAsset(mesh->GetMaterialReference(), AssetType::Material, region.m_Handles),
                                mesh->GetMaterialReference().IsValid()});
                    }
                    else if (const auto* sun = dynamic_cast<const Scene::DirectionalLightComponent*>(&component))
                    {
                        inputs.m_bHasLights |= sun->IsLightEnabled();
                        inputs.m_bCastsDirectionalShadows |= sun->IsLightEnabled() && sun->GetLightingSettings().m_CastShadows;
                    }
                    else if (const auto* local = dynamic_cast<const Scene::PointLightComponent*>(&component))
                        inputs.m_bHasLights |= local->GetLightingSettings().m_Enabled;
                    else if (dynamic_cast<const Scene::SkyLightComponent*>(&component))
                        inputs.m_bHasLights = true;
                });
            });
        }
        region.m_Staging.emplace(std::move(staging.GetValue()));
        region.m_StagedAt = Clock::now();
        region.m_AcquireMilliseconds = std::chrono::duration<double, std::milli>(acquired - start).count();
        region.m_StageMilliseconds = std::chrono::duration<double, std::milli>(region.m_StagedAt - acquired).count();
    }

    void GameInstance::InstallRegion(AssetId id, Region& region)
    {
        using Clock = std::chrono::steady_clock;
        const auto scriptCount = m_Scripts.size();
        try
        {
            if (!region.m_Staging)
                PrepareRegion(id, region, false);
            const auto start = Clock::now();
            Clock::duration attachTime{}, transformTime{}, bindTime{}, managedBindTime{}, validateTime{}, transactionTime{};
            Script::ManagedActivationTiming managed;
            const auto publish = [&] {
              const auto attachStart = Clock::now();
              transactionTime = attachStart - start;
              const Script::ScopedManagedActivationTiming trackManaged(managed);
              return region.m_Staging->PublishAdditive(m_World, [&](Scene::Actor& actor) {
                const auto beginPrepare = Clock::now();
                if (region.m_Actors.empty())
                    attachTime = beginPrepare - attachStart;
                region.m_Actors.push_back(actor.GetHandle());
                if (auto* root = actor.GetRootComponent(); root && root->GetAttachParent() == nullptr)
                    actor.SetActorLocation(actor.GetActorLocation() + region.m_Origin);
                const auto transformed = Clock::now();
                BindActorComponents(actor, region.m_Handles);
                const auto bound = Clock::now();
                if (m_Gameplay) m_Gameplay->BindRegionActor(actor);
                transformTime += transformed - beginPrepare;
                bindTime += bound - transformed;
                managedBindTime += Clock::now() - bound;
              }, [&](Scene::Actor& actor) {
                const auto startValidate = Clock::now();
                if (m_Gameplay) m_Gameplay->ValidateRegionActor(actor);
                actor.ForEachComponent([&](const Scene::ActorComponent& component) {
                    const auto* script = dynamic_cast<const Script::ScriptComponent*>(&component);
                    if (script && script->GetDiagnostics().HasErrors())
                        throw std::runtime_error("region script failed on " + actor.GetSceneObjectId().ToString() +
                            ": " + script->GetDiagnostics().GetRecords().back().m_Message);
                });
                validateTime += Clock::now() - startValidate;
              });
            };
            region.m_Actors.reserve(region.m_Staging->GetDocument().m_Actors.size());
            region.m_Actors = m_Gameplay ? m_Gameplay->PublishRegion(publish) : publish();
            const auto published = Clock::now();
            region.m_Staging.reset();
            region.m_PipelineInputs = {};
            const auto ms = [](auto duration) { return std::chrono::duration<double, std::milli>(duration).count(); };
            ANT_LOG(LogRegionPublication, Display, "Region published id={} actors={} assets={} acquireMs={} stageMs={} activateMs={}"
                " transactionMs={} attachMs={} placementMs={} bindMs={} managedBindMs={} validateMs={}"
                " managedCreateCount={} managedCreateMs={} createCommandMs={} maxCreateType={} maxCreateMs={}"
                " managedBeginCount={} managedBeginMs={} beginCommandMs={} maxBeginType={} maxBeginMs={} renderWaitMs={} ticket={}",
                id.ToString(), region.m_Actors.size(), region.m_Handles.size(), region.m_AcquireMilliseconds,
                region.m_StageMilliseconds, ms(published - start), ms(transactionTime), ms(attachTime),
                ms(transformTime), ms(bindTime), ms(managedBindTime), ms(validateTime),
                managed.m_Create.m_Calls, managed.m_Create.m_Milliseconds, managed.m_Create.m_NativeCommandMilliseconds,
                managed.m_Create.m_MaxType.data(), managed.m_Create.m_MaxMilliseconds,
                managed.m_BeginPlay.m_Calls, managed.m_BeginPlay.m_Milliseconds, managed.m_BeginPlay.m_NativeCommandMilliseconds,
                managed.m_BeginPlay.m_MaxType.data(), managed.m_BeginPlay.m_MaxMilliseconds,
                ms(start - region.m_StagedAt), region.m_Ticket);
        }
        catch (...)
        {
            m_Scripts.resize(scriptCount);
            region.m_Actors.clear();
            if (m_Gameplay) m_Gameplay->PruneRegionActors();
            throw;
        }
        region.m_bActive = true;
        ++m_RegionStats.m_Activations;
        const auto active = std::ranges::count_if(m_Regions, [](const auto& item) { return item.second.m_bActive; });
        m_RegionStats.m_PeakActive = std::max(m_RegionStats.m_PeakActive, static_cast<std::size_t>(active));
        m_Stream.Published(region.m_Ticket);
    }

    void GameInstance::UnloadRegion(Region& region)
    {
        const bool wasVisible = region.m_bActive;
        if (region.m_bActive)
        {
            for (auto actor : region.m_Actors) (void)m_World.DestroyActor(actor);
            m_World.EndFrame();
            std::erase_if(m_Scripts, [&](const ScriptBinding& binding) {
                return std::ranges::find(region.m_Actors, binding.m_Actor) != region.m_Actors.end();
            });
            region.m_Actors.clear();
            region.m_bActive = false;
            if (m_Gameplay) m_Gameplay->PruneRegionActors();
            ++m_RegionStats.m_Unloads;
        }
        region.m_Staging.reset();
        region.m_PipelineInputs = {};
        for (const auto& [id, handle] : region.m_Handles)
            if (handle.IsValid()) (void)m_Assets.Release(handle);
        region.m_Handles.clear();
        m_Stream.Release(std::exchange(region.m_Ticket, 0), wasVisible);
    }

    void GameInstance::RequestRegionsAt(const Math::Vector3& position)
    {
        // Acquire incoming leases before retiring outgoing owners so common dependencies remain resident.
        for (auto& [id, region] : m_Regions)
        {
            const auto offset = position - region.m_StreamingCenter;
            if (!region.m_Ticket && region.m_Failure.empty() && offset.Dot(offset) <= region.m_LoadRadius * region.m_LoadRadius)
                region.m_Ticket = m_Stream.Request(id, StreamPriority::Interactive);
        }
    }

    Ant::Status GameInstance::PrefetchRegions(std::optional<Math::Vector3> location) try
    {
        if (m_Regions.empty()) return Ant::Status::Success();
        if (!location)
        {
            const auto* camera = m_World.ResolveActor(FindCamera());
            if (!camera) return Ant::Status::Success(); // The camera may be spawned during BeginPlay.
            location = camera->GetComponent<Scene::CameraComponent>()->GetWorldTransform().GetPosition();
        }
        RequestRegionsAt(*location);
        return Ant::Status::Success();
    }
    catch (const std::exception& error) { return Ant::Status::Failure(error.what()); }

    Ant::Status GameInstance::PumpRegions(bool wait, const RegionTexturePreparation& prepareTextures,
                                         const RegionMeshPreparation& prepareMeshes,
                                         const RegionRenderPublication& renderPublished,
                                         const RegionPipelinePreparation& preparePipelines) try
    {
        m_Stream.AdvanceRegionFrame();
        if (m_Regions.empty()) return Ant::Status::Success();
        const auto* camera = m_World.ResolveActor(FindCamera());
        if (!camera) return Ant::Status::Failure("additive regions require a persistent camera");
        const auto position = camera->GetComponent<Scene::CameraComponent>()->GetWorldTransform().GetPosition();

        RequestRegionsAt(position);
        for (auto& [id, region] : m_Regions)
        {
            const auto offset = position - region.m_StreamingCenter;
            if (offset.Dot(offset) > region.m_UnloadRadius * region.m_UnloadRadius)
            {
                if (region.m_Ticket && !region.m_bActive) ++m_RegionStats.m_Cancellations;
                UnloadRegion(region);
                region.m_Failure.clear();
            }
        }
        for (auto& [id, region] : m_Regions)
        {
            if (!region.m_Ticket || region.m_bActive) continue;
            std::string error;
            const auto state = wait ? m_Stream.Wait(region.m_Ticket, error) : m_Stream.State(region.m_Ticket, error);
            if (state == StreamRequestState::Pending || state == StreamRequestState::Ready)
            {
                std::vector<Ant::SharedPtr<const StaticMeshAsset>> meshes;
                std::vector<Ant::SharedPtr<const TextureAsset>> textures;
                try
                {
                    bool pipelinesReady = true;
                    if (!wait && preparePipelines && state == StreamRequestState::Ready)
                    {
                        if (!region.m_Staging)
                            PrepareRegion(id, region, true);
                        pipelinesReady = preparePipelines(region.m_Ticket, region.m_PipelineInputs);
                    }
                    if (!wait && prepareMeshes)
                        meshes = m_Stream.ReadyStaticMeshes(region.m_Ticket);
                    if (!wait && prepareTextures)
                        textures = m_Stream.ReadyMaterialTextures(region.m_Ticket);
                    const bool meshesReady = wait || !prepareMeshes || prepareMeshes(meshes);
                    const bool texturesReady = wait || !prepareTextures || prepareTextures(textures);
                    if (state == StreamRequestState::Pending || !meshesReady || !texturesReady || !pipelinesReady)
                        continue;
                    InstallRegion(id, region);
                }
                catch (const std::exception& failure) { error = failure.what(); }
                if (region.m_bActive)
                {
                    if (!wait && renderPublished)
                        renderPublished(textures, meshes);
                    continue;
                }
            }
            UnloadRegion(region);
            region.m_Failure = id.ToString() + ": " + error;
            ++m_RegionStats.m_Failures;
            m_RegionStats.m_LastError = region.m_Failure;
            if (wait) return Ant::Status::Failure(m_RegionStats.m_LastError);
        }
        return Ant::Status::Success();
    }
    catch (const std::exception& error) { return Ant::Status::Failure(error.what()); }

    Ant::Status GameInstance::RestoreRegions(std::span<const std::string> scenes) try
    {
        std::vector<Region*> restore;
        for (const auto& text : scenes)
        {
            const auto id = AssetId::Parse(text);
            if (!id || !m_Regions.contains(id.GetValue()))
                return Ant::Status::Failure("saved additive scene is absent from region layout: " + text);
            restore.push_back(&m_Regions.at(id.GetValue()));
        }
        try
        {
            for (std::size_t index = 0; index < restore.size(); ++index)
            {
                auto& region = *restore[index];
                const auto id = AssetId::Parse(scenes[index]).GetValue();
                region.m_Ticket = m_Stream.Request(id, StreamPriority::Interactive);
                std::string error;
                if (m_Stream.Wait(region.m_Ticket, error) != StreamRequestState::Ready)
                    throw std::runtime_error(error);
                InstallRegion(id, region);
            }
        }
        catch (...)
        {
            for (auto* region : restore) UnloadRegion(*region);
            throw;
        }
        return Ant::Status::Success();
    }
    catch (const std::exception& error) { return Ant::Status::Failure(error.what()); }
}
