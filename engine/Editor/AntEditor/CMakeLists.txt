add_library(AntEditorCore STATIC
  Public/EditorAssetBrowserModel.h
  Public/EditorContext.h
  Public/EditorSceneDocument.h
  Public/EditorDiagnosticsModel.h
  Public/EditorInspectorModel.h
  Public/EditorLogBuffer.h
  Public/EditorPanelRegistry.h
  Public/EditorProjectBrowser.h
  Public/EditorSceneModel.h
  Public/EditorSelection.h
  Private/EditorAssetBrowserModel.cpp
  Private/EditorContext.cpp
  Private/EditorMaterialInstance.cpp
  Private/EditorVirtualPreview.cpp
  Private/EditorVirtualPreview.h
  Private/EditorSceneDocument.cpp
  Private/LegacyGameplayMigration.cpp
  Private/LegacyGameplayMigration.h
  Private/EditorSceneDocumentImpl.h
  Private/PrefabCommands.cpp
  Private/SceneDocumentTransactions.cpp
  Private/SceneDocumentScalarPatches.cpp
  Private/SceneDocumentActorPatches.cpp
  Private/SceneDocumentTransformPatches.cpp
  Private/SceneDocumentEdits.cpp
  Private/SceneDocumentEdits.h
  Private/SceneDocumentPublication.cpp
  Private/SceneDocumentPublication.h
  Private/EditorDiagnosticsModel.cpp
  Private/EditorInspectorModel.cpp
  Private/EditorLogBuffer.cpp
  Private/EditorPanelRegistry.cpp
  Private/ImGui/AssetBrowserPanel.cpp
  Private/ImGui/DiagnosticsReportPanel.cpp
  Private/ImGui/EditorDockspacePanel.cpp
  Private/ImGui/EditorImGuiPanels.h
  Private/ImGui/EditorSceneDialogs.h
  Private/ImGui/EditorPropertyFields.h
  Private/ImGui/EditorProjectBrowser.cpp
  Private/ImGui/EditorViewportPanel.cpp
  Private/ImGui/EnsurePanel.cpp
  Private/ImGui/InspectorPanel.cpp
  Private/ImGui/LogCategoryPanel.cpp
  Private/ImGui/LogConsolePanel.cpp
  Private/ImGui/SceneHierarchyPanel.cpp
  Private/EditorSceneModel.cpp
  Private/EditorSelection.cpp
)

add_library(Ant::EditorCore ALIAS AntEditorCore)

target_include_directories(AntEditorCore
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntEditorCore
  PUBLIC
    Ant::Asset
    Ant::Core
    Ant::Project
    Ant::Scene
    Ant::RenderCore
    Ant::Script
    Ant::Serialization
  PRIVATE
    Ant::ContentImport
    Ant::GameBuild
    Ant::GameFramework
    Ant::GeometryCore
    Ant::DebugUI
    Ant::Renderer
)

if(WIN32)
  target_link_libraries(AntEditorCore PRIVATE
    Ant::ImGui
    ole32
    uuid
  )

  target_compile_definitions(AntEditorCore PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )
endif()

ant_configure_target(AntEditorCore)
