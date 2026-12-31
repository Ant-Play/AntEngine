find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  add_test(NAME AntMaterialInstanceCook COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyMaterialInstanceCook.py"
    "--editor=$<TARGET_FILE:AntEditor>" "--cook=$<TARGET_FILE:AntCook>"
    "--runtime=$<TARGET_FILE:AntRuntime>"
    "--sample=${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject"
    "--scratch=${CMAKE_CURRENT_BINARY_DIR}/material-instance-cook")
  set_tests_properties(AntMaterialInstanceCook PROPERTIES TIMEOUT 210)
  if(WIN32)
    add_test(NAME AntEditorWorkspaceRendering COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorWorkspace.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorWorkspaceRendering PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    add_test(NAME AntEditorGallery COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorGallery.py"
      "$<TARGET_FILE:AntEditorTests>" "$<TARGET_FILE:AntEditor>" "$<TARGET_FILE:AntCook>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorGallery PROPERTIES TIMEOUT 270 RUN_SERIAL TRUE)
    add_test(NAME AntEditorConstructionGrid COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorGrid.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorConstructionGrid PROPERTIES TIMEOUT 270 RUN_SERIAL TRUE)
    add_test(NAME AntEditorLightMixer COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorLights.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorLightMixer PROPERTIES TIMEOUT 330 RUN_SERIAL TRUE)
    add_test(NAME AntEditorTextureInspection COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorTexture.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorTextureInspection PROPERTIES TIMEOUT 270 RUN_SERIAL TRUE)
    add_test(NAME AntEditorPipelineLibrary COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyPipelineLibrary.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorPipelineLibrary PROPERTIES TIMEOUT 320 SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
    add_test(NAME AntEditorManagedPreparation COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorPreparation.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorManagedPreparation PROPERTIES TIMEOUT 320 RUN_SERIAL TRUE)
    add_test(NAME AntEditorLauncherTransition COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorActivation.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorLauncherTransition PROPERTIES TIMEOUT 270 RUN_SERIAL TRUE)
    add_test(NAME AntEditorCameraPilot COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorCamera.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorCameraPilot PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE)
    add_test(NAME AntEditorComparison COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorComparison.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorComparison PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE)
    add_test(NAME AntEditorResidency COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorResidency.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorResidency PROPERTIES TIMEOUT 380 RUN_SERIAL TRUE)
    add_test(NAME AntEditorFrameTiming COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorTiming.py"
      "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(AntEditorFrameTiming PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    add_test(NAME AntEditorOrthoViews COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorGallery.py"
      "$<TARGET_FILE:AntEditorTests>" "$<TARGET_FILE:AntEditor>" "$<TARGET_FILE:AntCook>"
      "${CMAKE_CURRENT_BINARY_DIR}" --views)
    set_tests_properties(AntEditorOrthoViews PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    add_test(NAME AntEditorMaterialGraph COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorGallery.py"
      "$<TARGET_FILE:AntEditorTests>" "$<TARGET_FILE:AntEditor>" "$<TARGET_FILE:AntCook>"
      "${CMAKE_CURRENT_BINARY_DIR}" --graph)
    set_tests_properties(AntEditorMaterialGraph PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    add_test(NAME AntEditorSequenceMovie COMMAND "${Python3_EXECUTABLE}" -B
      "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorGallery.py"
      "$<TARGET_FILE:AntEditorTests>" "$<TARGET_FILE:AntEditor>" "$<TARGET_FILE:AntSequenceReadback>"
      "${CMAKE_CURRENT_BINARY_DIR}" --movie)
    set_tests_properties(AntEditorSequenceMovie PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE SKIP_RETURN_CODE 79)
    find_program(ANT_EDITOR_DOTNET_SDK dotnet)
    if(ANT_EDITOR_DOTNET_SDK)
      add_test(NAME AntEditorWindowsPackage COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorPackage.py"
        "$<TARGET_FILE:AntEditor>" "${CMAKE_CURRENT_BINARY_DIR}")
      set_tests_properties(AntEditorWindowsPackage PROPERTIES TIMEOUT 340 RUN_SERIAL TRUE)
      add_test(NAME AntEditorGameVariant COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyEditorGallery.py"
        "$<TARGET_FILE:AntEditorTests>" "$<TARGET_FILE:AntEditor>" "$<TARGET_FILE:AntCook>" "${CMAKE_CURRENT_BINARY_DIR}" --player)
      set_tests_properties(AntEditorGameVariant PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
      add_test(NAME AntGameTemplates COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyGameTemplates.py"
        "$<TARGET_FILE:AntEditor>" "$<TARGET_FILE:AntCook>" "${CMAKE_CURRENT_BINARY_DIR}")
      set_tests_properties(AntGameTemplates PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
      add_test(NAME AntGameTemplateRendering COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyGameTemplates.py"
        "$<TARGET_FILE:AntEditor>" "$<TARGET_FILE:AntCook>" "${CMAKE_CURRENT_BINARY_DIR}" --render)
      set_tests_properties(AntGameTemplateRendering PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE)
    endif()
  endif()
endif()
add_subdirectory(GameFramework)

function(ant_add_test_executable target_name)
  add_executable(${target_name}
    ${ARGN}
    TestSupport/CatchMain.cpp
  )

  target_include_directories(${target_name} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
  )

  target_link_libraries(${target_name} PRIVATE
    Ant::Catch2
  )

  ant_configure_target(${target_name})
  add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

ant_add_test_executable(AntGameplayTests Gameplay/GameplayTests.cpp Gameplay/PhysicsTests.cpp)
target_link_libraries(AntGameplayTests PRIVATE Ant::GameFramework)
target_include_directories(AntGameplayTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/Runtime/GameFramework/Private")

ant_add_test_executable(AntCoreTests
  Core/AtomicFileWriterTests.cpp
  Core/AssertTests.cpp
  Core/GuidTests.cpp
  Core/HandleTests.cpp
  Core/JsonTests.cpp
  Core/LogTests.cpp
  Core/MemoryTests.cpp
  Core/NameTests.cpp
  Core/PointerTests.cpp
  Core/PublicOwnershipBoundaryTests.cpp
  Core/ResultTests.cpp
  Core/SceneObjectIdTests.cpp
  Core/Sha256Tests.cpp
  Core/SourceLocationTests.cpp
  Core/TimeTests.cpp
  Core/VersionTests.cpp
  TestSupport/TestMacros.h
)

target_compile_definitions(AntCoreTests PRIVATE
  ANT_ENGINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
  ANT_CORE_CMAKE_PATH="${PROJECT_SOURCE_DIR}/engine/Runtime/Core/CMakeLists.txt"
  ANT_CORE_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Core/Public"
  ANT_REFLECTION_CMAKE_PATH="${PROJECT_SOURCE_DIR}/engine/Runtime/Reflection/CMakeLists.txt"
  ANT_REFLECTION_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Reflection/Public"
  ANT_SERIALIZATION_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Serialization/Public"
)

target_link_libraries(AntCoreTests PRIVATE
  Ant::Core
)

add_executable(AntMemoryTrackerNoAllocProbe
  Core/MemoryTrackerNoAllocProbe.cpp
)

target_link_libraries(AntMemoryTrackerNoAllocProbe PRIVATE
  Ant::Core
)

ant_configure_target(AntMemoryTrackerNoAllocProbe)
add_test(NAME AntMemoryTrackerNoAllocProbe COMMAND AntMemoryTrackerNoAllocProbe)
set_tests_properties(AntMemoryTrackerNoAllocProbe PROPERTIES SKIP_RETURN_CODE 91)

ant_add_test_executable(AntMathTests
  Math/AdvancedGeometryTests.cpp
  Math/AngleMathTests.cpp
  Math/BasicMathExpressionEvaluatorTests.cpp
  Math/BigIntegerTests.cpp
  Math/BoundsTests.cpp
  Math/BroadphaseTests.cpp
  Math/ColorTests.cpp
  Math/ColorListTests.cpp
  Math/ConvexHull2DTests.cpp
  Math/DoubleFloatTests.cpp
  Math/DynamicAABBTreeTests.cpp
  Math/DualQuatTests.cpp
  Math/GeometryTests.cpp
  Math/GeometryCoreParityTests.cpp
  Math/GeometryQueriesTests.cpp
  Math/GuardedIntTests.cpp
  Math/IntVectorTests.cpp
  Math/InterpCurveTests.cpp
  Math/IntervalRangeSetTests.cpp
  Math/FMathInterpolationTests.cpp
  Math/FloatPackerTests.cpp
  Math/LowDiscrepancyTests.cpp
  Math/MathFwdTests.cpp
  Math/MathCommonTests.cpp
  Math/MathHeaderTests.cpp
  Math/MathScalarUtilityTests.cpp
  Math/MathScalarParityTests.cpp
  Math/MatrixDeepParityTests.cpp
  Math/MatrixTests.cpp
  Math/MatrixTypesTests.cpp
  Math/MeshOccupancyTests.cpp
  Math/NarrowphaseTests.cpp
  Math/OctreeTests.cpp
  Math/PackedTypesTests.cpp
  Math/PlatformMathTests.cpp
  Math/PolynomialRootSolverTests.cpp
  Math/ProjectionFrustumTests.cpp
  Math/PrecisionCastTests.cpp
  Math/QuaternionDeepParityTests.cpp
  Math/QuaternionTests.cpp
  Math/RandomRangeTests.cpp
  Math/RandomSamplingTests.cpp
  Math/RandomStreamParityTests.cpp
  Math/NoiseTests.cpp
  Math/RealTypesTests.cpp
  Math/RenderRelativeMatrixTests.cpp
  Math/RotatorDeepParityTests.cpp
  Math/RotatorParityTests.cpp
  Math/SHMathTests.cpp
  Math/ShaderMathIncludeTests.cpp
  Math/SoAMathTests.cpp
  Math/SpatialQueryTests.cpp
  Math/SobolSpatialTests.cpp
  Math/StatisticsTests.cpp
  Math/StaticAABBTreeTests.cpp
  Math/TemplateTypeSystemTests.cpp
  Math/TransformBlendTests.cpp
  Math/TransformRelativeTests.cpp
  Math/TransformTests.cpp
  Math/TransformCalculusTests.cpp
  Math/TransformCalculus2DTests.cpp
  Math/TransformVectorizedTests.cpp
  Math/TypedInterpolationTests.cpp
  Math/VectorDeepParityTests.cpp
  Math/VectorParityTests.cpp
  Math/VectorizedMathTests.cpp
  Math/VectorTests.cpp
  Math/VectorRegisterBackendTests.cpp
  Math/VectorRegisterDoubleTests.cpp
  Math/VectorRegisterTests.cpp
  TestSupport/TestMacros.h
)

target_link_libraries(AntMathTests PRIVATE
  Ant::Core
  Ant::GeometryCore
  Ant::RenderCore
)

ant_add_test_executable(AntAssetTests
  Asset/HeightfieldAssetTests.cpp
  Asset/SkinGITraceTests.cpp
  Asset/VirtualAssetTests.cpp
  Asset/AssetContractsTests.cpp
  Asset/AssetIdentityTests.cpp
  Asset/AssetManagerTests.cpp
  Asset/AssetPublicationTests.cpp
  Asset/AssetRegistryTests.cpp
  Asset/AntMeshLoaderTests.cpp
)

target_compile_definitions(AntAssetTests PRIVATE
  ANT_ASSET_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Asset/Private"
  ANT_ASSET_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Asset/Fixtures"
  ANT_SAMPLE_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject"
  ANT_ASSET_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Asset/Public"
)

target_link_libraries(AntAssetTests PRIVATE
  Ant::Asset
  Ant::Project
)

ant_add_test_executable(AntContentImportTests
  Asset/ContentImportTests.cpp
)

target_compile_definitions(AntContentImportTests PRIVATE
  ANT_STATION_SOURCE_ART_DIR="${PROJECT_SOURCE_DIR}/Samples/RepairStation/SourceArt"
)

target_link_libraries(AntContentImportTests PRIVATE
  Ant::ContentImport
  Ant::Serialization
  Ant::EditorCore
)

ant_add_test_executable(AntProjectTests
  Project/ProjectTests.cpp
)

target_compile_definitions(AntProjectTests PRIVATE
  ANT_SAMPLE_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject"
)

target_link_libraries(AntProjectTests PRIVATE
  Ant::Project
)

ant_add_test_executable(AntReflectionTests
  Reflection/ReflectionCoreTests.cpp
  Reflection/ReflectionTransactionTests.cpp
)

target_compile_definitions(AntReflectionTests PRIVATE
  ANT_REFLECTION_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Reflection/Public"
)

target_link_libraries(AntReflectionTests PRIVATE
  Ant::Reflection
)

target_include_directories(AntReflectionTests PRIVATE
  ${PROJECT_SOURCE_DIR}/engine/Runtime/Reflection/Private
)

ant_add_test_executable(AntApplicationTests
  Application/CloseRequestTests.cpp
  Application/EngineLoopTests.cpp
  Application/InputEventTests.cpp
)

target_compile_definitions(AntApplicationTests PRIVATE
  ANT_APPLICATION_WINDOWS_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Application/Private/Windows"
)

target_link_libraries(AntApplicationTests PRIVATE
  Ant::Application
  Ant::Renderer
)

add_test(
  NAME EngineLoopStatusTests
  COMMAND AntApplicationTests "[Application][EngineLoop][Status]"
)

ant_add_test_executable(AntDebugUITests
  DebugUI/DebugUISystemTests.cpp
)

target_link_libraries(AntDebugUITests PRIVATE
  Ant::DebugUI
)

ant_add_test_executable(AntEditorTests
  Editor/EditorCoreTests.cpp
  Editor/EditorSceneDocumentTests.cpp
  Editor/AntEditorRunModeTests.cpp
  Editor/LevelAuthoringTests.cpp
  Editor/EditorGallery.cpp
  Editor/EditorSequenceTests.cpp
  Editor/EditorPerformanceTests.cpp
  Editor/EditorManagedTypesTests.cpp
  Editor/EditorInterfaceTests.cpp
  Editor/EditorGraphEditingTests.cpp
)

target_include_directories(AntEditorTests PRIVATE
  ${PROJECT_SOURCE_DIR}/programs/AntEditor/src
  ${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private
  ${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private/ImGui
)

target_compile_definitions(AntEditorTests PRIVATE
  ANT_EDITOR_EXECUTABLE="$<TARGET_FILE:AntEditor>"
  ANT_EDITOR_SMOKE_PROJECT="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject/Sample.antproject"
  ANT_ASSET_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Asset/Fixtures"
  ANT_SAMPLE_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject"
  ANT_DEFAULT_PROJECT_FILE="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject/Sample.antproject"
  ANT_EDITOR_PROGRAM_DIR="${PROJECT_SOURCE_DIR}/programs/AntEditor"
  ANT_EDITOR_CORE_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private"
  ANT_EDITOR_IMGUI_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private/ImGui"
)

target_link_libraries(AntEditorTests PRIVATE
  Ant::EditorCore
  Ant::GeometryCore
  Ant::DebugUI
  Ant::RHI
  Ant::Renderer
)
if(WIN32)
  target_include_directories(AntEditorTests PRIVATE ${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Private)
  target_link_libraries(AntEditorTests PRIVATE Ant::ImGui)
endif()
add_dependencies(AntEditorTests AntEditor)
add_custom_command(TARGET AntEditorTests POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
    "${PROJECT_SOURCE_DIR}/Templates/Games" "$<TARGET_FILE_DIR:AntEditorTests>/Templates/Games"
  VERBATIM)

add_executable(AntPrefabAuthoringScale Editor/PrefabAuthoringScale.cpp)
target_link_libraries(AntPrefabAuthoringScale PRIVATE Ant::EditorCore)
execute_process(COMMAND git rev-parse --short=12 HEAD
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
  OUTPUT_VARIABLE ant_prefab_scale_revision OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
target_compile_definitions(AntPrefabAuthoringScale PRIVATE
  ANT_PREFAB_SCALE_CONFIGURATION="$<CONFIG>"
  ANT_PREFAB_SCALE_REVISION="${ant_prefab_scale_revision}"
  ANT_PREFAB_SCALE_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject/Content"
  ANT_PREFAB_SCALE_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/prefab-authoring-scale/$<CONFIG>"
)
if(WIN32)
  target_compile_definitions(AntPrefabAuthoringScale PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
ant_configure_target(AntPrefabAuthoringScale)
foreach(instance_count IN ITEMS 10 100 1000)
  add_test(NAME AntPrefabAuthoringScale_${instance_count}
    COMMAND AntPrefabAuthoringScale --instances ${instance_count}
    CONFIGURATIONS Release RelWithDebInfo)
  set_tests_properties(AntPrefabAuthoringScale_${instance_count} PROPERTIES TIMEOUT 240)
endforeach()
add_test(NAME AntPrefabAuthoringScale_Production1000
  COMMAND AntPrefabAuthoringScale --instances 1000 --production --enforce-budgets
  CONFIGURATIONS Release RelWithDebInfo)
set_tests_properties(AntPrefabAuthoringScale_Production1000 PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
add_test(NAME AntSceneTransformScale_1000
  COMMAND AntPrefabAuthoringScale --transforms --instances 1000 --enforce-budgets
  CONFIGURATIONS Release RelWithDebInfo)
set_tests_properties(AntSceneTransformScale_1000 PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)

if(WIN32)
  add_executable(AntSequenceReadback Editor/SequenceReadback.cpp)
  target_compile_definitions(AntSequenceReadback PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(AntSequenceReadback PRIVATE ole32 mfplat mfuuid mfreadwrite)
  ant_configure_target(AntSequenceReadback)
  add_executable(AntEditorOpenProfile Editor/EditorOpenProfile.cpp)
  target_link_libraries(AntEditorOpenProfile PRIVATE Ant::EditorCore)
  target_compile_definitions(AntEditorOpenProfile PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  ant_configure_target(AntEditorOpenProfile)
  add_executable(AntEditorWorkspaceSession Editor/EditorWorkspaceSession.cpp)
  target_link_libraries(AntEditorWorkspaceSession PRIVATE Ant::EditorCore Ant::DebugUI Ant::Renderer Ant::ImGui Psapi)
  target_include_directories(AntEditorWorkspaceSession PRIVATE
    ${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private
    ${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private/ImGui)
  target_compile_definitions(AntEditorWorkspaceSession PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  ant_configure_target(AntEditorWorkspaceSession)
  add_custom_command(TARGET AntEditorWorkspaceSession POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
      "${PROJECT_SOURCE_DIR}/Templates/Games" "$<TARGET_FILE_DIR:AntEditorWorkspaceSession>/Templates/Games"
    VERBATIM)
  add_test(NAME AntEditorWorkspaceSession COMMAND AntEditorWorkspaceSession)
  set_tests_properties(AntEditorWorkspaceSession PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE)

  add_executable(AntViewportReleaseScale Editor/ViewportReleaseScale.cpp)
  target_link_libraries(AntViewportReleaseScale PRIVATE Ant::EditorCore Ant::DebugUI Ant::Renderer Ant::ImGui)
  target_include_directories(AntViewportReleaseScale PRIVATE
    ${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private
    ${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private/ImGui)
  target_compile_definitions(AntViewportReleaseScale PRIVATE
    NOMINMAX WIN32_LEAN_AND_MEAN
    ANT_PREFAB_SCALE_CONFIGURATION="$<CONFIG>"
    ANT_PREFAB_SCALE_REVISION="${ant_prefab_scale_revision}"
    ANT_PREFAB_SCALE_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject/Content"
  )
  ant_configure_target(AntViewportReleaseScale)
  add_test(NAME AntEditorColliderViewport COMMAND AntViewportReleaseScale
    "${CMAKE_CURRENT_BINARY_DIR}/m27-collider-viewport/$<CONFIG>"
    "${CMAKE_CURRENT_BINARY_DIR}/m27-collider-viewport/$<CONFIG>/report.json" --colliders)
  set_tests_properties(AntEditorColliderViewport PROPERTIES TIMEOUT 45)
endif()

ant_add_test_executable(AntRHITests
  RHI/RHITests.cpp
)

target_link_libraries(AntRHITests PRIVATE
  Ant::RHI
)

ant_add_test_executable(AntNullRHITests
  RHI/NullRHITests.cpp
)

target_link_libraries(AntNullRHITests PRIVATE
  Ant::NullRHI
)

if(WIN32)
  ant_add_test_executable(AntD3D12RHITests
    RHI/D3D12CommandSubmissionTests.cpp
    RHI/D3D12DepthBufferTests.cpp
    RHI/D3D12DeferredDeletionQueueTests.cpp
    RHI/D3D12FrameResourceTests.cpp
    RHI/D3D12GraphTests.cpp
    RHI/D3D12LifetimeSourceTests.cpp
    RHI/D3D12MaterialShaderTests.cpp
    RHI/D3D12ProgrammableTests.cpp
    RHI/D3D12ScreenAntialiasingTests.cpp
    RHI/D3D12MeshUniformUploadTests.cpp
    RHI/D3D12MeshTransformStateTests.cpp
    RHI/D3D12PipelineKeyTests.cpp
    RHI/D3D12RenderPassSourceTests.cpp
    RHI/D3D12TextureSourceTests.cpp
    RHI/ShaderArtifactTests.cpp
  )

  target_include_directories(AntD3D12RHITests PRIVATE
    ${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Private
  )

  target_compile_definitions(AntD3D12RHITests PRIVATE
    ANT_D3D12_RHI_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Private"
    ANT_RHI_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Public"
    ANT_SHADER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/engine/Shaders/Private"
    ANT_PROGRAMMABLE_SHADER_TEST_SOURCES="${PROJECT_SOURCE_DIR}/tests/RHI/ProjectShaders"
    ANT_SHADER_ARTIFACT_FILE="${PROJECT_BINARY_DIR}/ShaderArtifacts/$<CONFIG>/AntBuiltin.ashlib"
    ANT_SHADER_ARTIFACT_TEST_DIR="${CMAKE_CURRENT_BINARY_DIR}/ShaderArtifactTests/$<CONFIG>"
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )

  target_link_libraries(AntD3D12RHITests PRIVATE
    Ant::D3D12RHI
    Ant::ProjectShaderCompiler
  )
  ant_stage_builtin_shaders(AntD3D12RHITests)
  set_tests_properties(AntD3D12RHITests PROPERTIES WORKING_DIRECTORY "${PROJECT_BINARY_DIR}")
  ant_add_test_executable(AntD3D12TransientHeapTests RHI/D3D12TransientHeapTests.cpp)
  target_include_directories(AntD3D12TransientHeapTests PRIVATE
    ${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Private)
  target_compile_definitions(AntD3D12TransientHeapTests PRIVATE
    ANT_TRANSIENT_SHADER_FIXTURES="${PROJECT_SOURCE_DIR}/tests/RHI/ProjectShaders"
    NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(AntD3D12TransientHeapTests PRIVATE Ant::D3D12RHI Ant::ProjectShaderCompiler user32)
  set_tests_properties(AntD3D12TransientHeapTests PROPERTIES TIMEOUT 120)
  add_test(NAME ShaderArtifactLineEndings
    COMMAND "${CMAKE_COMMAND}"
      "-DCASE_DIR=${CMAKE_CURRENT_BINARY_DIR}/ShaderArtifactTests/$<CONFIG>/line-endings"
      "-DSHADER_SOURCE_DIR=${PROJECT_SOURCE_DIR}/engine/Shaders/Private"
      "-DSHADER_TOOL=$<TARGET_FILE:AntShaderBuild>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/RHI/ShaderArtifactLineEndings.cmake")
  foreach(case IN ITEMS constant resource vertex permutation compute surface)
    add_test(NAME ShaderArtifactLayoutRejects_${case}
      COMMAND "${CMAKE_COMMAND}"
        "-DCASE=${case}"
        "-DCASE_DIR=${CMAKE_CURRENT_BINARY_DIR}/ShaderArtifactTests/$<CONFIG>/${case}"
        "-DSHADER_SOURCE_DIR=${PROJECT_SOURCE_DIR}/engine/Shaders/Private"
        "-DSHADER_TOOL=$<TARGET_FILE:AntShaderBuild>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/RHI/ShaderArtifactLayoutMismatch.cmake")
  endforeach()
endif()

ant_add_test_executable(AntRenderCoreTests
  RenderCore/RenderFrameTests.cpp
  RenderCore/LevelSequenceTests.cpp
  RenderCore/RenderGraphTests.cpp
  RenderCore/RenderResourceTests.cpp
)

target_link_libraries(AntRenderCoreTests PRIVATE
  Ant::NullRHI
  Ant::RenderCore
)

ant_add_test_executable(AntSceneTests
  Scene/SceneAuthoringMutationTests.cpp
  Scene/SceneLifecycleTests.cpp
  Scene/SceneObjectRegistryTests.cpp
  Scene/WorldAuthoringSnapshotTests.cpp
  Scene/PreparedWorldReplacementCollisionTests.cpp
  Scene/PreparedWorldReplacementDestructionTests.cpp
  Scene/PreparedWorldReplacementFullGraphTests.cpp
  Scene/PreparedWorldReplacementGateTests.cpp
  Scene/PreparedWorldReplacementIsolationTests.cpp
  Scene/PreparedWorldReplacementPhaseTests.cpp
  Scene/SceneReflectionTests.cpp
)

target_link_libraries(AntSceneTests PRIVATE
  Ant::Core
  Ant::Scene
  Ant::Asset
)

target_include_directories(AntSceneTests PRIVATE
  ${PROJECT_SOURCE_DIR}/engine/Runtime/Scene/Private
  ${PROJECT_SOURCE_DIR}/engine/Runtime/Reflection/Private
)

add_executable(AntSceneRecycleNoAllocProbe
  Scene/SceneRecycleNoAllocProbe.cpp
)

target_link_libraries(AntSceneRecycleNoAllocProbe PRIVATE
  Ant::Core
  Ant::Scene
)

target_include_directories(AntSceneRecycleNoAllocProbe PRIVATE
  ${PROJECT_SOURCE_DIR}/engine/Runtime/Scene/Private
)

ant_configure_target(AntSceneRecycleNoAllocProbe)
add_test(NAME AntSceneRecycleNoAllocProbe COMMAND AntSceneRecycleNoAllocProbe)
add_test(
  NAME AntSceneReplacementRecycleNoAllocProbe
  COMMAND AntSceneRecycleNoAllocProbe --replacement-recycle
)
add_test(
  NAME AntSceneComponentRecycleNoAllocProbe
  COMMAND AntSceneRecycleNoAllocProbe --component-recycle
)

add_executable(AntSceneMutationBatchNoAllocProbe
  Scene/SceneMutationBatchNoAllocProbe.cpp
)

target_link_libraries(AntSceneMutationBatchNoAllocProbe PRIVATE
  Ant::Core
  Ant::Scene
)

target_include_directories(AntSceneMutationBatchNoAllocProbe PRIVATE
  ${PROJECT_SOURCE_DIR}/engine/Runtime/Scene/Private
  ${PROJECT_SOURCE_DIR}/engine/Runtime/Reflection/Private
)

ant_configure_target(AntSceneMutationBatchNoAllocProbe)
add_test(
  NAME AntSceneMutationBatchNoAllocProbe
  COMMAND AntSceneMutationBatchNoAllocProbe
)
add_test(
  NAME AntSceneMutationBatchTask4BReferenceNoAllocProbe
  COMMAND AntSceneMutationBatchNoAllocProbe --task4b-reference-patch
)
add_test(
  NAME AntSceneAuthoringSnapshotNoAllocProbe
  COMMAND AntSceneMutationBatchNoAllocProbe --task3f-snapshot
)

add_executable(SceneDocumentStorageHelper
  Editor/SceneDocumentStorageHelper.cpp
)

target_link_libraries(SceneDocumentStorageHelper PRIVATE
  Ant::Core
)

ant_configure_target(SceneDocumentStorageHelper)
add_dependencies(AntCoreTests SceneDocumentStorageHelper)

ant_add_test_executable(AntSerializationTests
  Serialization/SceneSerializationTests.cpp
)

target_compile_definitions(AntSerializationTests PRIVATE
  ANT_SCRIPT_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Script/Private"
  ANT_SERIALIZATION_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Serialization/Fixtures"
  ANT_SERIALIZATION_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Serialization/Private"
)

target_link_libraries(AntSerializationTests PRIVATE
  Ant::Serialization
  Ant::Script
)

target_include_directories(AntSerializationTests PRIVATE
  "${PROJECT_SOURCE_DIR}/engine/Runtime/Scene/Private"
)

ant_add_test_executable(SceneV2SerializationTests
  Serialization/SceneV2SerializationTests.cpp
)

target_link_libraries(SceneV2SerializationTests PRIVATE
  Ant::Serialization
)

ant_add_test_executable(AntScriptTests
  Script/ScriptComponentTests.cpp
)

target_link_libraries(AntScriptTests PRIVATE
  Ant::Script
  Ant::Asset
)

target_include_directories(AntScriptTests PRIVATE
  "${PROJECT_SOURCE_DIR}/engine/Runtime/Script/Private"
)

ant_add_test_executable(AntRendererTests
  Renderer/SceneBridgeTests.cpp
  Renderer/BasePassProcessorTests.cpp
  Renderer/FirstLightRendererTests.cpp
  Renderer/FirstLightRendererLifetimeTests.cpp
  Renderer/RenderSceneTests.cpp
  Renderer/StaticMeshRenderResourceTests.cpp
)

target_compile_definitions(AntRendererTests PRIVATE
  ANT_RENDERER_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/Public"
  ANT_RENDERER_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/Private"
  ANT_RENDERER_CMAKE_FILE="${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/CMakeLists.txt"
  ANT_D3D12_RHI_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Public"
  ANT_SANDBOX_SOURCE_DIR="${PROJECT_SOURCE_DIR}/programs/Sandbox/src"
  ANT_EDITOR_SOURCE_DIR="${PROJECT_SOURCE_DIR}/programs/AntEditor/src"
  ANT_EDITOR_IMGUI_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private/ImGui"
)

target_link_libraries(AntRendererTests PRIVATE
  Ant::Renderer
  Ant::Asset
  Ant::GameFramework
  Ant::NullRHI
  Ant::Scene
)

ant_add_test_executable(AntSandboxModeTests
  Sandbox/SandboxModeTests.cpp
)

target_include_directories(AntSandboxModeTests PRIVATE
  ${PROJECT_SOURCE_DIR}/programs/Sandbox/src
)

target_compile_definitions(AntSandboxModeTests PRIVATE
  ANT_SANDBOX_SOURCE_DIR="${PROJECT_SOURCE_DIR}/programs/Sandbox/src"
  ANT_DEFAULT_PROJECT_FILE="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject/Sample.antproject"
)

target_link_libraries(AntSandboxModeTests PRIVATE
  Ant::Asset
  Ant::Project
  Ant::RHI
  Ant::Renderer
  Ant::Scene
  Ant::Serialization
)

add_executable(AntRendererScale Renderer/SceneScale.cpp)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Renderer/ScaleBudget.json" ant_scale_budget)
string(JSON ant_visible_hash GET "${ant_scale_budget}" expected_visible_hash)
target_compile_definitions(AntRendererScale PRIVATE "ANT_SCALE_VISIBLE_HASH=${ant_visible_hash}ull")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Renderer/ScaleBudget.json")
foreach(metric IN ITEMS idle_sync dirty_sync two_view_cull visible_resolve)
  string(JSON budget_us GET "${ant_scale_budget}" p95_microseconds ${metric})
  string(TOUPPER "${metric}" upper_metric)
  target_compile_definitions(AntRendererScale PRIVATE "ANT_P95_${upper_metric}=${budget_us}")
endforeach()
foreach(metric IN ITEMS seed primitives lights dirty_per_frame warmup_frames measured_frames proxy_payload_bytes)
  string(JSON value GET "${ant_scale_budget}" ${metric})
  string(TOUPPER "${metric}" upper_metric)
  target_compile_definitions(AntRendererScale PRIVATE "ANT_SCALE_${upper_metric}=${value}")
endforeach()
target_link_libraries(AntRendererScale PRIVATE Ant::Renderer Ant::NullRHI Ant::Scene Ant::Asset)
ant_configure_target(AntRendererScale)
add_test(NAME AntRendererScale COMMAND AntRendererScale CONFIGURATIONS Release RelWithDebInfo)
set_tests_properties(AntRendererScale PROPERTIES TIMEOUT 240)

if(WIN32)
  add_executable(AntDirectionalLightingProof Renderer/DirectionalLightingProof.cpp)
  target_link_libraries(AntDirectionalLightingProof PRIVATE Ant::Renderer Ant::D3D12RHI Ant::Scene Ant::Asset)
  ant_configure_target(AntDirectionalLightingProof)
  ant_stage_builtin_shaders(AntDirectionalLightingProof)
  # Optional DXR 1.1 bench. No DXR device or external compiler is required by AntRuntime.
  add_executable(AntRayVisibilityStudy EXCLUDE_FROM_ALL Renderer/RayVisibilityStudy.cpp)
  target_link_libraries(AntRayVisibilityStudy PRIVATE d3d12 dxgi dxguid)
  ant_configure_target(AntRayVisibilityStudy)
  add_executable(AntAudioBusProof Gameplay/AudioBusProof.cpp)
  target_link_libraries(AntAudioBusProof PRIVATE Ant::Audio)
  ant_configure_target(AntAudioBusProof)
  add_executable(AntMotionProof Renderer/MotionAssetProof.cpp)
  target_include_directories(AntMotionProof PRIVATE "${PROJECT_SOURCE_DIR}/engine/Runtime/GameFramework/Private")
  target_link_libraries(AntMotionProof PRIVATE Ant::GameFramework Ant::D3D12RHI d3dcompiler)
  ant_configure_target(AntMotionProof)
  add_executable(AntDynamicLightingProof Renderer/DynamicLightingProof.cpp Renderer/DiffuseGIRayProof.cpp)
  target_include_directories(AntDynamicLightingProof PRIVATE "${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/Private")
  target_link_libraries(AntDynamicLightingProof PRIVATE Ant::Renderer Ant::D3D12RHI Ant::Scene Ant::Asset)
  ant_configure_target(AntDynamicLightingProof)
  ant_stage_builtin_shaders(AntDynamicLightingProof)
  add_test(NAME AntDynamicLightingProof COMMAND AntDynamicLightingProof "${CMAKE_CURRENT_BINARY_DIR}/dynamic-lighting-proof/$<CONFIG>")
  set_tests_properties(AntDynamicLightingProof PROPERTIES TIMEOUT 180)
  add_executable(AntAlderCreekAuthoringProof Editor/AlderCreekAuthoringProof.cpp Renderer/AlderCreekMaterialProof.cpp)
  target_link_libraries(AntAlderCreekAuthoringProof PRIVATE Ant::EditorCore Ant::ContentImport Ant::D3D12RHI Ant::Renderer)
  ant_configure_target(AntAlderCreekAuthoringProof)
  ant_stage_builtin_shaders(AntAlderCreekAuthoringProof)
  add_executable(AntVirtualRenderingProof Renderer/VirtualRenderingProof.cpp)
  target_include_directories(AntVirtualRenderingProof PRIVATE "${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/Private")
  target_link_libraries(AntVirtualRenderingProof PRIVATE Ant::Renderer Ant::D3D12RHI Ant::Scene Ant::Asset)
  ant_configure_target(AntVirtualRenderingProof)
  ant_stage_builtin_shaders(AntVirtualRenderingProof)
  add_test(NAME AntVirtualRenderingProof COMMAND AntVirtualRenderingProof "${CMAKE_CURRENT_BINARY_DIR}/virtual-rendering-proof/$<CONFIG>")
  set_tests_properties(AntVirtualRenderingProof PROPERTIES TIMEOUT 180)
  add_executable(AntPhase3FrameBenchmark Renderer/Phase3FrameBenchmark.cpp)
  target_link_libraries(AntPhase3FrameBenchmark PRIVATE Ant::Renderer Ant::D3D12RHI Ant::Scene Ant::Asset)
  ant_configure_program(AntPhase3FrameBenchmark)
  ant_stage_builtin_shaders(AntPhase3FrameBenchmark)
  add_executable(AntPhase3RenderProof Renderer/Phase3RenderProof.cpp)
  target_link_libraries(AntPhase3RenderProof PRIVATE Ant::Renderer Ant::D3D12RHI Ant::Scene Ant::Asset)
  ant_configure_program(AntPhase3RenderProof)
  ant_stage_builtin_shaders(AntPhase3RenderProof)
  add_test(NAME AntPhase3RenderProof COMMAND AntPhase3RenderProof "${CMAKE_CURRENT_BINARY_DIR}/phase3-render-proof/$<CONFIG>")
  set_tests_properties(AntPhase3RenderProof PROPERTIES TIMEOUT 180)
  add_executable(AntGalleryReadback Integration/GalleryReadback.cpp)
  target_link_libraries(AntGalleryReadback PRIVATE Ant::GameFramework Ant::Renderer Ant::D3D12RHI)
  ant_configure_program(AntGalleryReadback)
  ant_stage_builtin_shaders(AntGalleryReadback)
  add_test(NAME AntDirectionalLightingProof COMMAND AntDirectionalLightingProof "${CMAKE_CURRENT_BINARY_DIR}/lighting-proof/$<CONFIG>")
  add_test(NAME AntPhase2Gallery COMMAND "${CMAKE_COMMAND}"
    "-DEDITOR=$<TARGET_FILE:AntEditor>" "-DCOOK=$<TARGET_FILE:AntCook>"
    "-DREADBACK=$<TARGET_FILE:AntGalleryReadback>"
    "-DGALLERY=${PROJECT_SOURCE_DIR}/Samples/Phase2Gallery" "-DEVIDENCE=${CMAKE_CURRENT_BINARY_DIR}/phase2-gallery/$<CONFIG>"
    "-DLINK_TOOL=${CMAKE_LINKER}" -P "${CMAKE_CURRENT_SOURCE_DIR}/Integration/VerifyPhase2Gallery.cmake")
  set_tests_properties(AntPhase2Gallery PROPERTIES TIMEOUT 240)
endif()
