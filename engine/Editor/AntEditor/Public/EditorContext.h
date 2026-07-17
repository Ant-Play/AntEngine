#pragma once

#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "EditorAssetBrowserModel.h"
#include "EditorDiagnosticsModel.h"
#include "EditorLogBuffer.h"
#include "EditorSelection.h"
#include "ProjectContext.h"
#include "TypeRegistry.h"
#include "World.h"
#include "Templates/SharedPtr.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Ant::Editor
{
    struct EditorProjectOpenResult final
    {
        bool m_bSuccess = false;
        std::string m_ErrorMessage;
        std::vector<Ant::Asset::AssetDiagnostic> m_Diagnostics;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };

    class EditorContext final
    {
    public:
        EditorContext();
        ~EditorContext();

        EditorContext(const EditorContext&) = delete;
        EditorContext& operator=(const EditorContext&) = delete;
        EditorContext(EditorContext&&) = delete;
        EditorContext& operator=(EditorContext&&) = delete;

        [[nodiscard]] Ant::Scene::World& GetWorld() noexcept;
        [[nodiscard]] const Ant::Scene::World& GetWorld() const noexcept;
        [[nodiscard]] Ant::Reflection::TypeRegistry& GetTypeRegistry() noexcept;
        [[nodiscard]] const Ant::Reflection::TypeRegistry& GetTypeRegistry() const noexcept;
        [[nodiscard]] EditorSelection& GetSelection() noexcept;
        [[nodiscard]] const EditorSelection& GetSelection() const noexcept;
        [[nodiscard]] EditorAssetBrowserModel& GetAssetBrowserModel() noexcept;
        [[nodiscard]] const EditorAssetBrowserModel& GetAssetBrowserModel() const noexcept;
        [[nodiscard]] EditorLogBuffer& GetLogBuffer() noexcept;
        [[nodiscard]] const EditorLogBuffer& GetLogBuffer() const noexcept;
        [[nodiscard]] Ant::SharedPtr<EditorLogBuffer> GetLogBufferSink() noexcept;
        [[nodiscard]] EditorDiagnosticsModel& GetDiagnosticsModel() noexcept;
        [[nodiscard]] const EditorDiagnosticsModel& GetDiagnosticsModel() const noexcept;
        [[nodiscard]] EditorProjectOpenResult OpenProject(const std::filesystem::path& projectFile);
        [[nodiscard]] EditorProjectOpenResult RescanProject();
        [[nodiscard]] EditorAssetLoadResult LoadSceneAsset(const EditorAssetEntry& entry);
        [[nodiscard]] const Ant::Project::ProjectContext& GetProjectContext() const noexcept;
        [[nodiscard]] const Ant::Asset::AssetRegistry& GetAssetRegistry() const noexcept;
        [[nodiscard]] Ant::Asset::AssetRegistry& GetAssetRegistry() noexcept;
        [[nodiscard]] Ant::Asset::AssetManager& GetAssetManager() noexcept;
        [[nodiscard]] const Ant::Asset::AssetManager& GetAssetManager() const noexcept;
        void AdoptWorldAssetAcquisitions(
            std::vector<Ant::Asset::AssetHandle> acquisitions);

    private:
        void ReleaseWorldAssetAcquisitions() noexcept;

        Ant::Reflection::TypeRegistry m_TypeRegistry;
        Ant::Scene::World m_World;
        EditorSelection m_Selection;
        EditorAssetBrowserModel m_AssetBrowserModel;
        Ant::SharedPtr<EditorLogBuffer> m_LogBuffer;
        EditorDiagnosticsModel m_DiagnosticsModel;
        Ant::Project::ProjectContext m_ProjectContext;
        Ant::Asset::AssetRegistry m_AssetRegistry;
        Ant::Asset::AssetImporter m_AssetImporter;
        Ant::Asset::AssetManager m_AssetManager;
        Ant::Asset::AssetHandle m_LoadedSceneAssetHandle;
        std::vector<Ant::Asset::AssetHandle> m_WorldAssetAcquisitions;
    };
}
